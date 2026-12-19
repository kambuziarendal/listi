// SPDX-License-Identifier: MIT
#include "SubtitleProvider.h"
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

namespace ListiNet {
using Listi::ValidPlainUtf8;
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

// Use an explicit language code, optionally followed by the .forced role, e.g.
// Film.es.srt, Film_es.srt or Film.en-US.forced.vtt. The audio language on the item does not identify captions.
bool MatchesLanguage(const std::string &leaf, const std::string &language) {
  if (!PlainLine(leaf, 255) || leaf.front() == '.' || leaf.find_first_of("/\\") != leaf.npos)
    return false;
  const auto dot = leaf.rfind('.');
  if (dot == leaf.npos) return false;
  auto stem = Lower(leaf.substr(0, dot));
  constexpr std::string_view forced = ".forced";
  if (stem.size() > forced.size() && stem.compare(stem.size() - forced.size(), forced.size(), forced) == 0)
    stem.resize(stem.size() - forced.size());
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

bool ValidIdentifier(const std::string &id) {
  return !id.empty() && id.size() <= 100 && id.find_first_not_of(kItemChars) == id.npos &&
         id != "." && id != "..";
}

bool Restricted(const BMessage &record) {
  for (auto key : {"access-restricted-item", "access-restricted", "is_dark", "private", "restricted", "blocked"}) {
    if (record.GetBool(key, false) || record.GetDouble(key, 0) != 0 || record.HasMessage(key))
      return true;
    auto flag = Lower(record.GetString(key, ""));
    if (!flag.empty() && flag != "false" && flag != "0" && flag != "no") return true;
  }
  for (auto key : {"access", "visibility", "status"}) {
    const auto state = Lower(record.GetString(key, ""));
    if (state == "private" || state == "restricted" || state == "blocked" || state == "dark")
      return true;
  }
  return false;
}

// Rights are optional source metadata, not an access gate or a license
// inferred by Listi. Flatten control whitespace for one WebVTT NOTE line.
std::string NoteText(std::string text) {
  if (text.size() > 4096 || !ValidPlainUtf8(text)) return {};
  for (char &c : text) if (c == '\r' || c == '\n' || c == '\t') c = ' ';
  if (text.find_first_not_of(' ') == text.npos || text.find("-->") != text.npos) return {};
  return text;
}

std::string CreditField(const BMessage &metadata, const char *key) {
  auto single = NoteText(metadata.GetString(key, ""));
  if (!single.empty()) return single;
  BMessage values;
  if (metadata.FindMessage(key, &values) != B_OK || values.what != B_JSON_MESSAGE_WHAT_ARRAY)
    return {};
  const int32 count = values.CountNames(B_ANY_TYPE);
  if (count > 16) return {};
  std::string result;
  for (int32 i = 0; i < count; ++i) {
    auto value = NoteText(values.GetString(std::to_string(i).c_str(), ""));
    if (value.empty()) continue;
    if (!result.empty()) result += "; ";
    result += value;
    if (result.size() > 4096) return {};
  }
  return result;
}

struct Credits { std::string creator, rightsLink, rights; };

Credits ReadCredits(const BMessage &record) {
  Credits result;
  result.creator = CreditField(record, "creator");
  result.rightsLink = CreditField(record, "licenseurl");
  result.rights = CreditField(record, "rights");
  if (result.rights.empty()) result.rights = CreditField(record, "license");
  if (result.rights.empty()) result.rights = CreditField(record, "possible-copyright-status");
  return result;
}

struct Track {
  bool srt;
  size_t size;
  std::string sha1;
  Credits credits;
};
struct Item {
  std::string title;
  Credits credits;
  std::map<std::string, Track> tracks;
};

Item ReadItem(const std::string &id, const std::string &language) {
  Require(ValidIdentifier(id), "Enter an exact Internet Archive item identifier, not a URL or title.");
  const auto code = SubtitleLanguage(language);
  auto json = SubtitleGet("https://archive.org/metadata/" + id, kMetadataLimit);
  BMessage root, metadata, files;
  Require(BJson::Parse(json.data(), json.size(), root) == B_OK &&
          root.FindMessage("metadata", &metadata) == B_OK && id == metadata.GetString("identifier", "") &&
          root.FindMessage("files", &files) == B_OK && files.what == B_JSON_MESSAGE_WHAT_ARRAY,
          "This Internet Archive item has no usable metadata or file list.");
  Require(!Restricted(root) && !Restricted(metadata), "Access to this Internet Archive item is restricted.");
  Item item;
  item.title = NoteText(metadata.GetString("title", ""));
  if (item.title.empty()) item.title = id;
  item.credits = ReadCredits(metadata);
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
    if (Restricted(file)) continue;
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
    item.tracks.emplace(leaf, Track{srt, size, sha1, ReadCredits(file)});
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
    const auto line = block.substr(0, newline);
    const auto arrow = line.find_first_not_of(" \t", 12);
    Require(arrow != line.npos && arrow > 12 && line.substr(arrow, 3) == "-->",
            "Unsupported SubRip cue timing.");
    const auto second = line.find_first_not_of(" \t", arrow + 3);
    Require(second != line.npos && second > arrow + 3 && line.size() - second == 12 &&
            line[8] == ',' && line[second + 8] == ',', "Unsupported SubRip cue timing.");
    std::string timing = std::string(line.substr(0, 12)) + " --> " + std::string(line.substr(second));
    timing[8] = timing[25] = '.';
    cues.append(timing).append(block.substr(newline)).append("\n\n");
  }
  return cues;
}
}

std::vector<ArchiveSubtitleItem> SearchArchiveItems(const std::string &query, const std::string &language) {
  SubtitleLanguage(language); // IA indexes the recording language, not the language of each track.
  Require(PlainLine(query, 200) && query.find_first_not_of(' ') != query.npos &&
          query.find_first_of("/\\") == query.npos, "Enter a public film title, not a file path or URL.");
  std::string phrase;
  for (char c : query) {
    if (c == '"') phrase += '\\';
    phrase += c;
  }
  const std::string expression = "mediatype:movies AND title:\"" + phrase +
      "\" AND (format:\"SubRip\" OR format:\"Web Video Text Tracks\") AND NOT access-restricted-item:true";
  const auto url = "https://archive.org/advancedsearch.php?q=" + SubtitleEncode(expression) +
      "&fl[]=identifier,title,access-restricted-item,is_dark,private,restricted,blocked&rows=30&output=json";
  const auto json = SubtitleGet(url, 256 * 1024);
  BMessage root, response, docs;
  Require(BJson::Parse(json.data(), json.size(), root) == B_OK &&
          root.FindMessage("response", &response) == B_OK && response.FindMessage("docs", &docs) == B_OK &&
          docs.what == B_JSON_MESSAGE_WHAT_ARRAY, "Internet Archive returned an incomplete film search.");
  const int32 count = docs.CountNames(B_ANY_TYPE);
  Require(count <= 30, "Internet Archive returned more films than requested.");
  std::vector<ArchiveSubtitleItem> matches;
  std::set<std::string> seen;
  for (int32 i = 0; i < count; ++i) {
    BMessage row;
    Require(docs.FindMessage(std::to_string(i).c_str(), &row) == B_OK, "Invalid film search result.");
    std::string id = row.GetString("identifier", ""), title = row.GetString("title", "");
    if (!Restricted(row) && ValidIdentifier(id) && PlainLine(title, 500) && seen.insert(id).second)
      matches.push_back({id, title});
  }
  return matches;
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
  std::string vtt = "WEBVTT\n\nNOTE Internet Archive\nTitle: " + listing.title;
  const auto &source = listing.credits;
  const auto &file = track.credits;
  if (!source.creator.empty()) vtt += "\nCredited creator: " + source.creator;
  if (!source.rightsLink.empty()) vtt += "\nItem rights link: " + source.rightsLink;
  if (!source.rights.empty()) vtt += "\nItem rights: " + source.rights;
  if (!file.creator.empty() && file.creator != source.creator) vtt += "\nSubtitle creator: " + file.creator;
  if (!file.rightsLink.empty() && file.rightsLink != source.rightsLink)
    vtt += "\nSubtitle rights link: " + file.rightsLink;
  if (!file.rights.empty() && file.rights != source.rights) vtt += "\nSubtitle rights: " + file.rights;
  if (source.rightsLink.empty() && source.rights.empty() && file.rightsLink.empty() && file.rights.empty())
    vtt += "\nNo rights information supplied by the item.";
  vtt += "\nItem: https://archive.org/details/" + item + "\nOriginal: " + download +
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
