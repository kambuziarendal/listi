// SPDX-License-Identifier: MIT
#include "PluginLoader.h"
#include "SpokenLibrary.h"
#include "AudioMetadata.h"
#include "MusicRecognitionStore.h"
#include <algorithm>
#include <cctype>
#include <cerrno>
#include <dirent.h>
#include <fcntl.h>
#include <memory>
#include <set>
#include <unistd.h>
#ifdef __HAIKU__
#include <fs_info.h>
#endif
#include <cstdio>
#include <filesystem>
#include <limits>
#include <stdexcept>
#include <string_view>
#include <sys/stat.h>

namespace Listi {
namespace fs = std::filesystem;
namespace {
bool Digit(char c) { return c >= '0' && c <= '9'; }

int NaturalCompare(std::string_view a, std::string_view b) {
  size_t i = 0, j = 0;
  while (i < a.size() && j < b.size()) {
    if (Digit(a[i]) && Digit(b[j])) {
      size_t endA = i, endB = j;
      while (endA < a.size() && Digit(a[endA])) ++endA;
      while (endB < b.size() && Digit(b[endB])) ++endB;
      while (i < endA && a[i] == '0') ++i;
      while (j < endB && b[j] == '0') ++j;
      if (endA - i != endB - j) return endA - i < endB - j ? -1 : 1;
      int diff = a.compare(i, endA-i, b, j, endB-j);
      if (diff) return diff;
      i = endA; j = endB;
    } else {
      int diff = std::tolower(static_cast<unsigned char>(a[i++])) -
                 std::tolower(static_cast<unsigned char>(b[j++]));
      if (diff) return diff;
    }
  }
  return (i < a.size()) - (j < b.size());
}

bool IsDiscDirectory(const std::string &name) {
  const auto *plugin = MediaDiscPlugin();
  return plugin && plugin->isSpokenDisc(name.c_str());
}

std::string KeyField(const std::string& field) {
  return std::to_string(field.size()) + ":" + field;
}

void AddFile(std::map<std::string, SpokenGroup>& groups, const fs::path& path,
             const struct stat& file, AudioMetadata meta, bool podcasts) {
  auto parent = path.parent_path();
  if (!podcasts && IsDiscDirectory(parent.filename())) parent = parent.parent_path();
  std::string creator = meta.author;
  if (creator.empty()) creator = meta.tags.albumArtist;
  if (creator.empty()) creator = meta.tags.artist;
  auto baseTitle = meta.tags.title.empty() ? path.stem().string() : meta.tags.title;
  std::string title = podcasts ? meta.show : meta.tags.album;
  if (title.empty()) title = meta.tags.album;
  const bool singleBook = !podcasts && title.empty() &&
      (NaturalCompare(path.extension().string(), ".m4b") == 0 || !meta.chapters.empty());
  if (title.empty()) title = singleBook ? baseTitle : parent.filename().string();
  if (title.empty()) title = parent.string();
  // A show can feature different episode authors. Its series and directory
  // define it; audiobook authors, on the other hand, distinguish books.
  std::string key;
  if (podcasts) {
    key = "show:" + KeyField(parent.string()) + KeyField(title) + KeyField("");
  } else {
    struct stat node = file;
    if (!singleBook && (lstat(parent.c_str(), &node) || !S_ISDIR(node.st_mode)))
      throw std::runtime_error("Audiobook folder changed during scan.");
    // Display titles may come from the folder name. Only actual album tags
    // distinguish books within a folder; neither a move nor a rename does.
    key = "book-node:" + std::to_string(node.st_dev) + ":" + std::to_string(node.st_ino)
        + ":" + KeyField(meta.tags.album) + KeyField(creator);
  }
  auto& group = groups[key];
  group.key = key;
  group.title = title;
  group.creator = podcasts ? "" : creator;
  SpokenPart part{path.string(), MusicFileStamp(file), baseTitle, meta.date,
                  meta.tags.disc, meta.tags.track, 0, meta.tags.durationMs};
  if (part.date.empty() && meta.tags.year > 0) part.date = std::to_string(meta.tags.year);
  if (podcasts || meta.chapters.empty()) {
    group.parts.push_back(std::move(part));
    return;
  }
  // Ignore malformed chapter tables rather than displaying guessed offsets.
  int64_t previous = -1;
  for (const auto& chapter : meta.chapters) {
    if (chapter.startMs <= previous || (part.endMs > 0 && chapter.startMs >= part.endMs)) {
      group.parts.push_back(std::move(part));
      return;
    }
    previous = chapter.startMs;
  }
  if (meta.chapters.front().startMs > 0) {
    auto intro = part;
    intro.endMs = meta.chapters.front().startMs;
    group.parts.push_back(std::move(intro));
  }
  for (size_t i = 0; i < meta.chapters.size(); ++i) {
    auto chapter = part;
    chapter.startMs = meta.chapters[i].startMs;
    if (i + 1 < meta.chapters.size()) chapter.endMs = meta.chapters[i+1].startMs;
    chapter.title = meta.chapters[i].title.empty() ? "Chapter " + std::to_string(i+1) : meta.chapters[i].title;
    group.parts.push_back(std::move(chapter));
  }
}
}

SpokenLibrary ReadSpokenLibrary(const std::string& folder, bool podcasts, const std::atomic<bool>& cancelled) {
  const auto *media = MediaPlugin();
  if (!media) throw std::runtime_error("Install listi_media to browse audiobooks and podcasts.");
  SpokenLibrary result;
  std::map<std::string, SpokenGroup> grouped;
  struct stat rootInfo{};
  if (lstat(folder.c_str(), &rootInfo) || !S_ISDIR(rootInfo.st_mode))
    throw std::runtime_error("Select a local library folder.");
#ifdef __HAIKU__
  fs_info volume{};
  if (fs_stat_dev(rootInfo.st_dev, &volume) != B_OK || (volume.flags & B_FS_IS_SHARED))
    throw std::runtime_error("Select a local library folder, not a shared volume.");
#endif
  const auto root = fs::canonical(folder);
  struct Directory { fs::path path; ino_t node; };
  std::vector<Directory> folders{{root, rootInfo.st_ino}};
  std::set<ino_t> visited;
  while (!folders.empty() && !cancelled) {
    auto dir = std::move(folders.back());
    folders.pop_back();
    // Check the opened handle, not just the path we saw while listing its
    // parent. Never descend into links, mounted volumes or directory cycles.
    const int fd = open(dir.path.c_str(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    std::unique_ptr<DIR, int(*)(DIR*)> listing(fd >= 0 ? fdopendir(fd) : nullptr, closedir);
    if (fd >= 0 && !listing) close(fd);
    struct stat opened{};
    if (!listing || fstat(fd, &opened) || opened.st_dev != rootInfo.st_dev || opened.st_ino != dir.node) {
      if (dir.path == root) throw std::runtime_error("Cannot read this library folder.");
      ++result.skipped;
      continue;
    }
    if (!visited.insert(opened.st_ino).second) continue;
    while (!cancelled) {
      errno = 0;
      const auto* entry = readdir(listing.get());
      if (!entry) { if (errno) ++result.skipped; break; }
      const std::string name = entry->d_name;
      if (name == "." || name == "..") continue;
      struct stat info{};
      if (fstatat(fd, name.c_str(), &info, AT_SYMLINK_NOFOLLOW)) { ++result.skipped; continue; }
      if (info.st_dev != rootInfo.st_dev) continue;
      const fs::path path = dir.path / name;
      if (S_ISDIR(info.st_mode)) { folders.push_back({path, info.st_ino}); continue; }
      if (!S_ISREG(info.st_mode) || (!IsMusicFilename(path) && !IsExtendedAudioFilename(path))) continue;
      try {
        auto metadata = ReadAudioMetadata(path, info, false);
        if (!metadata.valid) { ++result.skipped; continue; }
        AddFile(grouped, path, info, std::move(metadata), podcasts);
      } catch (const std::runtime_error&) { ++result.skipped; }
    }
  }
  for (auto& entry : grouped) {
    auto& parts = entry.second.parts;
    const auto describe = [](const SpokenPart &part) {
      return ListiPlaybackPartV1{{part.date.data(), part.date.size()},
                                {part.path.data(), part.path.size()},
                                part.disc, part.track, part.startMs};
    };
    const auto natural = [](ListiMediaBytesV1 a, ListiMediaBytesV1 b) {
      return NaturalCompare({a.bytes, a.size}, {b.bytes, b.size});
    };
    std::sort(parts.begin(), parts.end(), [&](const auto &a, const auto &b) {
      const auto first = describe(a), second = describe(b);
      return media->partBefore(&first, &second, podcasts, natural) != 0;
    });
    result.groups.push_back(std::move(entry.second));
  }
  std::sort(result.groups.begin(), result.groups.end(), [](const auto& a, const auto& b) {
    int diff = NaturalCompare(a.title, b.title);
    if (!diff) diff = NaturalCompare(a.creator, b.creator);
    return diff ? diff < 0 : a.key < b.key;
  });
  return result;
}
std::string EpisodeKey(const SpokenPart& part) {
  return "episode:" + part.path;
}
bool SameSpokenFile(const SpokenPart& part) {
  struct stat info{};
  return lstat(part.path.c_str(), &info) == 0 && S_ISREG(info.st_mode) && MusicFileStamp(info) == part.stamp;
}
size_t SpokenPartAt(const SpokenGroup& group, const std::string& path, int64_t ms) {
  for (size_t i = 0; i < group.parts.size(); ++i) {
    const auto& part = group.parts[i];
    if (part.path == path && part.startMs <= ms &&
        (i + 1 == group.parts.size() || group.parts[i+1].path != path || group.parts[i+1].startMs > ms))
      return i;
  }
  return group.parts.size();
}
std::string SpokenTime(int64_t ms) {
  char buf[48];
  const auto s = static_cast<long long>(ms / 1000);
  const int remainder = static_cast<int>(ms % 1000);
  snprintf(buf, sizeof(buf), "%lld:%02d:%02d", s/3600, int(s/60%60), int(s%60));
  if (!remainder) return buf;
  char fraction[8];
  snprintf(fraction, sizeof(fraction), ".%03d", remainder);
  return std::string(buf) + fraction;
}
int64_t ParseSpokenTime(const std::string& text) {
  const std::string error = "Enter seconds, m:ss or h:mm:ss (optional milliseconds).";
  int64_t total = 0; size_t start = 0; int components = 0;
  auto dot = text.find('.');
  auto end = dot == std::string::npos ? text.size() : dot;
  while (start <= end) {
    auto colon = text.find(':', start);
    if (colon == std::string::npos || colon > end) colon = end;
    if (colon == start || ++components > 3) throw std::runtime_error(error);
    int64_t n = 0;
    for (size_t i = start; i < colon; ++i) {
      if (!Digit(text[i]) || n > 1000000000) throw std::runtime_error(error);
      n = n*10 + text[i]-'0';
    }
    if (components > 1 && n > 59) throw std::runtime_error(error);
    if (total > (std::numeric_limits<int64_t>::max()/1000000 - n)/60) throw std::runtime_error(error);
    total = total*60 + n;
    if (colon == end) break;
    start = colon + 1;
  }
  int64_t ms = total*1000;
  if (dot != std::string::npos) {
    const auto len = text.size() - dot - 1;
    if (len < 1 || len > 3) throw std::runtime_error(error);
    int scale = 100;
    for (size_t i = dot+1; i < text.size(); ++i, scale/=10) {
      if (!Digit(text[i])) throw std::runtime_error(error);
      ms += (text[i]-'0') * scale;
    }
  }
  return ms;
}
}
