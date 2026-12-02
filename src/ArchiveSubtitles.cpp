// SPDX-License-Identifier: MIT
#include "SubtitleDownload.h"
#include "SubtitleHttp.h"
#include "DynamicLibrary.h"
#include "PlainUtf8.h"

#include <Json.h>
#include <JsonMessageWriter.h>
#include <openssl/sha.h>

#include <algorithm>
#include <array>
#include <charconv>
#include <map>
#include <set>
#include <stdexcept>
#include <string_view>

namespace Listi {
namespace {
constexpr size_t kTrackLimit = 1024 * 1024;
constexpr size_t kMetadataLimit = 2 * 1024 * 1024;
constexpr std::string_view kLetters = "abcdefghijklmnopqrstuvwxyz";
constexpr std::string_view kItemChars = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789._-";

void Require(bool ok, const char *why) {
  if (!ok) throw std::runtime_error(why);
}

bool PlainLine(const std::string &text, size_t limit) {
  return !text.empty() && text.size() <= limit && ValidPlainUtf8(text) &&
         text.find_first_of("\r\n\t") == text.npos && text.find("-->") == text.npos;
}

std::string Lower(std::string text) {
  for (char &c : text) if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
  return text;
}

// Use only an explicit final code, e.g. Film.es.srt, Film_es.srt or
// Film.en-US.vtt. The audio language on the item does not identify captions.
bool MatchesLanguage(const std::string &leaf, const std::string &language) {
  if (!PlainLine(leaf, 255) || leaf.front() == '.' || leaf.find_first_of("/\\") != leaf.npos)
    return false;
  const auto dot = leaf.rfind('.');
  if (dot == leaf.npos) return false;
  auto stem = Lower(leaf.substr(0, dot));
  auto boundary = stem.find_last_of("._-");
  auto code = stem.substr(boundary + 1);
  if (code.size() == 2 && boundary != stem.npos && stem[boundary] != '.') {
    const auto base = stem.substr(0, boundary);
    const auto previous = base.substr(base.find_last_of("._-") + 1);
    if ((previous.size() == 2 || previous.size() == 3) &&
        previous.find_first_not_of(kLetters) == previous.npos)
      code = previous + "-" + code;
  }
  return code == language;
}

// Keep a narrow, explicit list of reusable license declarations. The item
// is the source of the declaration, not an authority on every uploaded film.
std::string LicenseUrl(const std::string &raw) {
  constexpr std::string_view https = "https://creativecommons.org/";
  constexpr std::string_view http = "http://creativecommons.org/";
  std::string path;
  if (raw.compare(0, https.size(), https) == 0) path = raw.substr(https.size());
  else if (raw.compare(0, http.size(), http) == 0) path = raw.substr(http.size());
  else return {};
  if (path.empty() || path.back() != '/') path += '/';
  if (path == "publicdomain/zero/1.0/") return std::string(https) + path;
  for (auto kind : {"by", "by-sa"}) {
    for (auto version : {"1.0", "2.0", "2.5", "3.0", "4.0"}) {
      if (path == std::string("licenses/") + kind + "/" + version + "/")
        return std::string(https) + path;
    }
  }
  return {};
}

std::string CreditedCreators(const BMessage &metadata) {
  const std::string single = metadata.GetString("creator", "");
  if (PlainLine(single, 400)) return single;
  BMessage values;
  if (metadata.FindMessage("creator", &values) != B_OK || values.what != B_JSON_MESSAGE_WHAT_ARRAY)
    return {};
  const int32 count = values.CountNames(B_ANY_TYPE);
  if (count < 1 || count > 16) return {};
  std::string result;
  for (int32 i = 0; i < count; ++i) {
    const std::string creator = values.GetString(std::to_string(i).c_str(), "");
    if (!PlainLine(creator, 400)) return {};
    if (i) result += "; ";
    result += creator;
  }
  return result;
}

struct Track {
  bool srt;
  size_t size;
  std::string sha1;
};
struct Item {
  std::string title, creator, license;
  std::map<std::string, Track> tracks;
};

Item ReadItem(const std::string &id, const std::string &language) {
  Require(!id.empty() && id.size() <= 100 && id.find_first_not_of(kItemChars) == id.npos &&
          id != "." && id != "..", "Enter an exact Internet Archive item identifier, not a URL or title.");
  const auto code = SubtitleLanguage(language);
  auto json = SubtitleGet("https://archive.org/metadata/" + id, kMetadataLimit);
  BMessage root, metadata, files;
  Require(BJson::Parse(json.data(), json.size(), root) == B_OK &&
          root.FindMessage("metadata", &metadata) == B_OK && id == metadata.GetString("identifier", "") &&
          root.FindMessage("files", &files) == B_OK && files.what == B_JSON_MESSAGE_WHAT_ARRAY,
          "This Internet Archive item has no usable metadata or file list.");
  Item item;
  item.title = metadata.GetString("title", "");
  item.creator = CreditedCreators(metadata);
  item.license = LicenseUrl(metadata.GetString("licenseurl", ""));
  Require(PlainLine(item.title, 500) && !item.creator.empty() && !item.license.empty(),
          "This item must credit its creator and declare a CC BY, CC BY-SA or CC0 license.");
  const int32 count = files.CountNames(B_ANY_TYPE);
  Require(count <= 4096, "The Internet Archive item has too many files.");
  std::set<std::string> seen;
  for (int32 i = 0; i < count; ++i) {
    BMessage file;
    Require(files.FindMessage(std::to_string(i).c_str(), &file) == B_OK,
            "Internet Archive returned an incomplete file list.");
    const std::string leaf = file.GetString("name", "");
    if (!MatchesLanguage(leaf, code)) continue;
    Require(seen.insert(leaf).second, "Internet Archive lists a subtitle filename more than once.");
    const std::string ext = Lower(leaf.substr(leaf.rfind('.') + 1));
    const std::string format = file.GetString("format", "");
    const bool srt = ext == "srt" && format == "SubRip";
    if (!srt && (ext != "vtt" || format != "Web Video Text Tracks")) continue;
    if (std::string_view(file.GetString("source", "")) != "original") continue;
    const std::string bytes = file.GetString("size", "");
    size_t size = 0;
    auto parsed = std::from_chars(bytes.data(), bytes.data() + bytes.size(), size);
    const std::string sha1 = Lower(file.GetString("sha1", ""));
    if (parsed.ec != std::errc() || parsed.ptr != bytes.data() + bytes.size() ||
        size == 0 || size > kTrackLimit || sha1.size() != 40 ||
        sha1.find_first_not_of("0123456789abcdef") != sha1.npos) continue;
    item.tracks.emplace(leaf, Track{srt, size, sha1});
  }
  return item;
}

// SHA-1 here checks the digest published in IA's file inventory over HTTPS;
// it is not an author signature or an independent claim about licensing.
std::string ArchiveDigest(const std::string &data) {
  static DynamicLibrary crypto({"libcrypto.so.3", "libcrypto.so.1.1", "libcrypto.so"});
  std::array<unsigned char, SHA_DIGEST_LENGTH> digest{};
  Require(crypto.Available() && LIBCALL(crypto, SHA1)(
          reinterpret_cast<const unsigned char *>(data.data()), data.size(), digest.data()),
          "Cannot verify the Internet Archive file checksum.");
  constexpr char hex[] = "0123456789abcdef";
  std::string result;
  for (auto byte : digest) {
    result += hex[byte >> 4];
    result += hex[byte & 15];
  }
  return result;
}

std::string NormalizeLines(std::string_view bytes) {
  Require(ValidPlainUtf8(bytes), "The subtitle must be UTF-8 text.");
  if (bytes.substr(0, 3) == "\xef\xbb\xbf") bytes.remove_prefix(3);
  std::string text;
  text.reserve(bytes.size());
  for (size_t i = 0; i < bytes.size(); ++i) {
    if (bytes[i] == '\r') {
      if (i + 1 < bytes.size() && bytes[i + 1] == '\n') ++i;
      text += '\n';
    } else text += bytes[i];
  }
  return text;
}

std::string ConvertSrt(std::string_view text) {
  std::string cues;
  while (!text.empty()) {
    const auto start = text.find_first_not_of('\n');
    if (start == text.npos) break;
    text.remove_prefix(start);
    const auto end = text.find("\n\n");
    auto block = text.substr(0, end);
    text.remove_prefix(end == text.npos ? text.size() : end + 2);
    auto newline = block.find('\n');
    auto first = block.substr(0, newline);
    if (!first.empty() && first.find_first_not_of("0123456789") == first.npos && newline != block.npos) {
      cues.append(first).append("\n");
      block.remove_prefix(newline + 1);
      newline = block.find('\n');
    }
    Require(newline != block.npos, "A SubRip cue has no timed subtitle text.");
    std::string timing(block.substr(0, newline));
    Require(timing.size() == 29 && timing[8] == ',' && timing[25] == ',' &&
            timing.compare(12, 5, " --> ") == 0, "Unsupported SubRip cue timing.");
    timing[8] = timing[25] = '.';
    cues.append(timing).append(block.substr(newline)).append("\n\n");
  }
  return cues;
}
}

std::vector<std::string> FindArchiveSubtitles(const std::string &item, const std::string &language) {
  const auto listing = ReadItem(item, language);
  std::vector<std::string> names;
  for (const auto &track : listing.tracks) names.push_back(track.first);
  return names;
}

std::string FetchArchiveVtt(const std::string &item, const std::string &trackLeaf, const std::string &language) {
  // Fetch a fresh inventory and match the selected original filename exactly.
  const auto listing = ReadItem(item, language);
  const auto found = listing.tracks.find(trackLeaf);
  Require(found != listing.tracks.end(), "This original subtitle is no longer available for that language.");
  const auto &track = found->second;
  const std::string download = "https://archive.org/download/" + item + "/" + SubtitleEncode(trackLeaf);
  // A small original can be shorter than IA's intermediate redirect body.
  auto bytes = SubtitleGet(download, std::max(track.size, size_t{4096}));
  Require(bytes.size() == track.size && ArchiveDigest(bytes) == track.sha1,
          "The subtitle does not match the item's file size and checksum.");
  auto text = NormalizeLines(bytes);
  std::string vtt = "WEBVTT\n\nNOTE Internet Archive\nTitle: " + listing.title +
      "\nCredited creator: " + listing.creator + "\nItem license: " + listing.license +
      "\nItem: https://archive.org/details/" + item + "\nOriginal: " + download +
      (track.srt ? "\nConverted from SubRip to WebVTT by Listi.\n\n" : "\nAttribution added by Listi.\n\n");
  if (track.srt) vtt += ConvertSrt(text);
  else {
    ValidateSubtitleVtt(text);
    vtt += text.substr(sizeof("WEBVTT\n\n") - 1);
  }
  ValidateSubtitleVtt(vtt);
  return vtt;
}
}
