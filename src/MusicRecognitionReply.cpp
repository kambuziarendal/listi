// SPDX-License-Identifier: MIT
#include "MusicRecognitionReply.h"
#include <Json.h>
#include <JsonMessageWriter.h>
#include <cmath>
#include <map>
#include <set>
#include <stdexcept>

namespace Listi {
namespace {
// Preserve UTF-8 bytes (including supplementary Unicode) in local paths.
void AppendQuoted(std::string& json, const std::string& value) {
  static const char hex[] = "0123456789abcdef";
  json += '"';
  for (unsigned char c : value) {
    if (c == '"' || c == '\\') {
      json += '\\';
      json += c;
    } else if (c < 0x20) {
      json += "\\u00";
      json += hex[c >> 4];
      json += hex[c & 15];
    } else json += c;
  }
  json += '"';
}
}

std::string MusicRequest(const std::vector<MusicSource>& sources,
                         const std::string& client, const std::string& user) {
  std::string json = "{\"paths\":[";
  for (size_t i = 0; i < sources.size(); ++i) {
    if (i) json += ',';
    AppendQuoted(json, sources[i].path);
  }
  json += "],\"client\":";
  AppendQuoted(json, client);
  if (!user.empty()) {
    json += ",\"user\":";
    AppendQuoted(json, user);
  }
  return json + '}';
}

namespace {
[[noreturn]] void BadReply() {
  throw std::runtime_error("The music helper returned an invalid or incomplete response.");
}

template<class F> void Each(const BMessage& parent, const char* field, F visit) {
  BMessage array;
  if (parent.FindMessage(field, &array) != B_OK || array.what != B_JSON_MESSAGE_WHAT_ARRAY)
    BadReply();
  const int32 count = array.CountNames(B_ANY_TYPE);
  for (int32 i = 0; i < count; ++i) {
    BMessage item;
    if (array.FindMessage(std::to_string(i).c_str(), &item) != B_OK ||
        item.what != B_JSON_MESSAGE_WHAT_OBJECT)
      BadReply();
    visit(item);
  }
}

MusicTags TrackTags(const BMessage& track) {
  MusicTags tags;
  tags.artist = track.GetString("artist", "");
  tags.title = track.GetString("title", "");
  return tags;
}
}

MusicResults ReadMusicReply(std::vector<MusicSource> sources, const MusicLookupReply& reply) {
  BMessage root;
  if (BJson::Parse(reply.json.data(), reply.json.size(), root) != B_OK ||
      root.what != B_JSON_MESSAGE_WHAT_OBJECT)
    BadReply();
  const std::string status = root.GetString("status", "");
  if (status == "error")
    throw std::runtime_error(root.GetString("message", "The music lookup failed."));
  if (!reply.successful || status != "ok")
    BadReply();

  MusicResults result;
  result.sources = std::move(sources);
  result.matches.resize(result.sources.size());
  std::map<std::string, size_t> byPath;
  for (size_t i = 0; i < result.sources.size(); ++i)
    byPath.emplace(result.sources[i].path, i);
  auto trackIndex = [&](const BMessage& track) {
    const auto entry = byPath.find(track.GetString("path", ""));
    if (entry == byPath.end())
      BadReply();
    return entry->second;
  };
  std::set<size_t> seen;
  Each(root, "tracks", [&](const BMessage& track) {
    const size_t i = trackIndex(track);
    if (!seen.insert(i).second)
      BadReply();
    Each(track, "matches", [&](const BMessage& match) {
      MusicRecording rec{match.GetString("recording_id", ""), TrackTags(match)};
      if (rec.id.empty()) BadReply();
      if (!rec.tags.title.empty() || !rec.tags.artist.empty())
        result.matches[i].push_back(std::move(rec));
    });
  });
  if (seen.size() != result.sources.size())
    BadReply();

  std::set<std::string> editions;
  Each(root, "releases", [&](const BMessage& row) {
    MusicRelease release{row.GetString("id", ""), row.GetString("title", ""),
                         row.GetString("artist", ""), row.GetString("year", ""),
                         row.GetString("country", ""), {}, {}};
    if (release.id.empty() || !editions.insert(release.id).second)
      BadReply();
    release.tracks.resize(result.sources.size());
    release.editions.resize(result.sources.size());
    seen.clear();
    Each(row, "tracks", [&](const BMessage& track) {
      const size_t i = trackIndex(track);
      const double number = track.GetDouble("track", 0);
      if (!seen.insert(i).second || !(number >= 1 && number <= INT32_MAX && std::floor(number) == number))
        BadReply();
      auto tags = TrackTags(track);
      tags.track = static_cast<int32_t>(number);
      tags.album = release.title;
      release.tracks[i] = std::move(tags);
      auto& edition = release.editions[i];
      edition.releaseId = CanonicalMusicBrainzId(release.id);
      const auto id = CanonicalMusicBrainzId(track.GetString("track_id", ""));
      const auto disc = track.GetDouble("disc", 0), position = track.GetDouble("position", 0);
      auto positive = [](double n) { return n >= 1 && n <= INT32_MAX && std::floor(n) == n; };
      if (!edition.releaseId.empty() && !id.empty() && positive(disc) && positive(position))
        edition = {edition.releaseId, id, int(disc), int(position)};
    });
    if (seen.size() != result.sources.size())
      BadReply();
    result.releases.push_back(std::move(release));
  });
  return result;
}
}
