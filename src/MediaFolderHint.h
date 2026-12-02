// SPDX-License-Identifier: MIT
#pragma once
#include "MediaFolderKind.h"

#include <algorithm>
#include <initializer_list>
#include <regex>
#include <set>
#include <string_view>
#include <utility>
#include <vector>

namespace Listi {
namespace MediaFolderNames {
inline bool OneOf(std::string_view value, std::initializer_list<std::string_view> values) {
  return std::find(values.begin(), values.end(), value) != values.end();
}

struct Name {
  std::string stem, ext;
  explicit Name(std::string leaf) {
    for (char &c : leaf) if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
    const auto dot = leaf.rfind('.');
    if (dot != leaf.npos) ext = leaf.substr(dot + 1);
    stem = leaf.substr(0, dot);
  }
  bool Subtitle() const { return OneOf(ext, {"srt", "vtt", "ass", "ssa", "sub"}); }
  bool Sidecar() const { return Subtitle() || OneOf(ext, {"nfo", "jpg", "jpeg", "png"}); }
};

inline bool Language(std::string_view part) {
  const auto region = part.find('-');
  if (region != part.npos) {
    const auto suffix = part.substr(region + 1);
    if (suffix.size() != 2 || suffix.find_first_not_of("abcdefghijklmnopqrstuvwxyz") != suffix.npos)
      return false;
    part = part.substr(0, region);
  }
  if (part.size() == 2) return part.find_first_not_of("abcdefghijklmnopqrstuvwxyz") == part.npos;
  return OneOf(part, {"ara", "chi", "ces", "cze", "dan", "deu", "dut", "eng", "fin", "fra", "fre",
                      "ger", "heb", "hin", "isl", "ita", "jpn", "kor", "nld", "nno", "nob", "nor",
                      "pol", "por", "rus", "spa", "swe", "tur", "ukr", "zho"});
}

// Return the unique matching video stem; two files with the same folded stem
// or both Film and Film.en matching Film.en.srt are ambiguous.
inline std::string SidecarOwner(const Name &file, const std::map<std::string, size_t> &videos) {
  if (!file.Sidecar() || file.stem.empty()) return {};
  std::string owner;
  std::string stem = file.stem;
  bool mayStripFlag = true, mayStripLanguage = true;
  for (;;) {
    const auto found = videos.find(stem);
    if (found != videos.end()) {
      if (found->second != 1 || !owner.empty()) return {};
      owner = stem;
    }
    if (!file.Subtitle()) break;
    const auto dot = stem.rfind('.');
    if (dot == stem.npos) break;
    const auto qualifier = std::string_view(stem).substr(dot + 1);
    if (mayStripFlag && OneOf(qualifier, {"sdh", "forced", "cc"})) {
      mayStripFlag = false;
    } else if (mayStripLanguage && Language(qualifier)) {
      mayStripLanguage = false;
      mayStripFlag = false;
    } else break;
    stem.resize(dot);
  }
  return owner;
}

inline bool RecordingOrProject(const std::string &stem) {
  // Positive camera/capture and editing conventions, not guesses about genres.
  static const std::regex camera(
      R"(^(img|vid|mov|mvi|pxl|dsc[nf]?|dji|gopr|gp|gx|gh|mvimg|c)[_. -]*[0-9])");
  static const std::regex project(
      R"((^|[_. -])(clip|take|render|export|edit|project|recording|capture|screencast|screen[ _-]recording|footage)([0-9_. -]|$))");
  static const std::regex timestamp(R"(^[0-9]{4}[-_.]?[0-9]{2}[-_.]?[0-9]{2}([t _.\-0-9]|$))");
  return std::regex_search(stem, camera) || std::regex_search(stem, project) ||
         std::regex_search(stem, timestamp);
}

struct Episode { std::string show; int key; };
inline bool ReadEpisode(const std::string &stem, Episode &out) {
  static const std::regex pattern(
      R"((^|[_. -])(?:s([0-9]{1,2})e([0-9]{1,3})|([0-9]{1,2})x([0-9]{2,3}))($|[_. -]))");
  std::smatch match;
  if (!std::regex_search(stem, match, pattern)) return false;
  out.show = stem.substr(0, match.position());
  const int seasonGroup = match[2].matched ? 2 : 4;
  out.key = std::stoi(match[seasonGroup]) * 1000 + std::stoi(match[seasonGroup + 1]);
  return true;
}
} // namespace MediaFolderNames

// Caller supplies ALL direct entries as ordinary-file leaf names. If the scan
// is filtered, partial or contains other node types, do not ask for a hint.
// No file access, metadata reads, decoding or writes happen here.
inline MediaFolderKind SuggestMediaFolderKind(const std::vector<std::string> &regularLeaves) {
  using namespace MediaFolderNames;
  // Suggestions are optional. Keep passive work bounded on large listings.
  if (regularLeaves.size() < 2 || regularLeaves.size() > 4096) return MediaFolderKind::None;
  size_t music = 0, episodeFiles = 0, videoFiles = 0;
  std::map<std::string, size_t> videos;
  std::set<int> episodeKeys;
  std::string show;
  std::vector<Name> sidecars;
  for (const auto &leaf : regularLeaves) {
    if (leaf.empty() || leaf.front() == '.' || leaf.find('/') != leaf.npos)
      return MediaFolderKind::None;
    Name name(leaf);
    if (name.stem.empty() || RecordingOrProject(name.stem)) return MediaFolderKind::None;
    if (OneOf(name.ext, {"mp3", "flac", "m4a", "opus", "oga", "wav", "aac"})) {
      ++music;
    } else if (OneOf(name.ext, {"mp4", "m4v", "mkv", "mov", "avi", "webm", "mpg", "mpeg", "ogv"})) {
      ++videos[name.stem];
      ++videoFiles;
      Episode episode;
      if (ReadEpisode(name.stem, episode)) {
        if (episodeFiles && show != episode.show) return MediaFolderKind::None;
        show = episode.show;
        ++episodeFiles;
        episodeKeys.insert(episode.key);
      }
    } else if (name.Sidecar()) {
      sidecars.push_back(std::move(name));
    } else return MediaFolderKind::None;
  }
  if (music == regularLeaves.size() && music >= 4) return MediaFolderKind::Music;
  if (music || videos.empty()) return MediaFolderKind::None;
  std::set<std::string> subtitled;
  for (const auto &sidecar : sidecars) {
    const auto owner = SidecarOwner(sidecar, videos);
    if (owner.empty()) return MediaFolderKind::None;
    if (sidecar.Subtitle()) subtitled.insert(owner);
  }
  if (episodeFiles) {
    if (episodeFiles == videoFiles && episodeKeys.size() >= 2) return MediaFolderKind::Series;
    return MediaFolderKind::None;
  }
  return subtitled.size() == videos.size() ? MediaFolderKind::Movies : MediaFolderKind::None;
}
}
