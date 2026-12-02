// SPDX-License-Identifier: MIT
#include "Album.h"
#include "DirectoryFinalization.h"
#include "ExclusiveFileOutput.h"
#include "FileProperties.h"
#include "InspectorContent.h"
#include "PlainUtf8.h"
#include "VirtualFile.h"

#include <MediaFile.h>
#include <MediaTrack.h>
#include <Node.h>
#include <fs_info.h>
#include <algorithm>
#include <charconv>
#include <filesystem>
#include <cstring>
#include <stdexcept>
#include <strings.h>

namespace Listi {
namespace {
namespace fs = std::filesystem;

void CheckSource(const MusicSource &source) {
  struct stat st;
  if (lstat(source.path.c_str(), &st) || !S_ISREG(st.st_mode) ||
      MusicFileStamp(st) != source.stamp)
    throw std::runtime_error("A track changed. Reopen the album: " + source.path);
}

template<class Integer = int>
Integer Number(std::string_view text) {
  Integer n = 0;
  const auto result = std::from_chars(text.data(), text.data() + text.size(), n);
  return result.ec == std::errc{} && result.ptr == text.data() + text.size() && n > 0 ? n : 0;
}

int DiscFolder(const std::string &name) {
  for (const std::string_view prefix : {"cd", "disc", "disk"}) {
    if (strncasecmp(name.c_str(), prefix.data(), prefix.size())) continue;
    std::string_view suffix(name);
    suffix.remove_prefix(prefix.size());
    while (!suffix.empty() && suffix.front() == ' ') suffix.remove_prefix(1);
    return Number(suffix);
  }
  return 0;
}

int64_t MediaDuration(const std::string &path) {
  Inspector::Input stream(path);
  // Only probe local audio streams. A playlist renamed to .mp3 is not media to open.
  unsigned char header[4];
  if (stream.ReadAt(0, header, sizeof(header)) != sizeof(header)) return 0;
  const bool mp3 = !memcmp(header, "ID3", 3) || (header[0] == 0xff && (header[1] & 0xe0) == 0xe0);
  if (!mp3 && memcmp(header, "fLaC", 4)) return 0;
  BMediaFile file(&stream);
  if (file.InitCheck() != B_OK) return 0;
  for (int32 i = 0; i < std::min<int32>(file.CountTracks(), 128); ++i) {
    auto *track = file.TrackAt(i);
    if (!track) continue;
    media_format fmt{};
    const auto duration = track->EncodedFormat(&fmt) == B_OK &&
        (fmt.type == B_MEDIA_ENCODED_AUDIO || fmt.type == B_MEDIA_RAW_AUDIO)
        ? track->Duration() : 0;
    file.ReleaseTrack(track);
    if (duration > 0) return duration / 1000;
  }
  return 0;
}

AlbumTrack ReadTrack(const std::string &path, const struct stat &st, int disc) {
  AlbumTrack track;
  track.source = {path, MusicFileStamp(st)};
  track.format = !strcasecmp(fs::path(path).extension().c_str(), ".flac") ? "FLAC" : "MP3";
  auto &tags = track.tags;
  tags = ReadAlbumTags(path, st);
  const auto chosen = RecognizedMusicTags(path, st);
  BNode node(path.c_str());
  auto field = [&](std::string &tag, const std::string &accepted, const char *key) {
    if (!accepted.empty()) tag = accepted;
    else {
      const auto stored = AttributeCell(node, key, nullptr, B_STRING_TYPE);
      if (!stored.empty()) tag = stored;
    }
  };
  field(tags.artist, chosen.artist, "Audio:Artist");
  field(tags.title, chosen.title, "Media:Title");
  field(tags.album, chosen.album, "Audio:Album");
  const int storedTrack = Number(AttributeCell(node, "Audio:Track", nullptr, B_INT32_TYPE));
  if (chosen.track > 0) tags.track = chosen.track;
  else if (storedTrack > 0) tags.track = storedTrack;
  const int storedYear = Number(AttributeCell(node, "Media:Year", nullptr, B_INT32_TYPE));
  if (storedYear > 0 && storedYear <= 9999) tags.year = storedYear;
  const auto storedMicros = Number<int64_t>(AttributeCell(node, "Media:Length", nullptr, B_INT64_TYPE));
  if (storedMicros >= 1000) tags.durationMs = storedMicros / 1000;
  if (!tags.disc) tags.disc = disc;
  if (!tags.durationMs) tags.durationMs = MediaDuration(path);
  CheckSource(track.source);
  return track;
}

int CoverPriority(const std::string &name) {
  const char *names[] = {"cover.jpg", "cover.jpeg", "cover.png", "folder.jpg", "folder.png",
                         "front.jpg", "front.png"};
  for (size_t i = 0; i < sizeof(names) / sizeof(*names); ++i)
    if (!strcasecmp(name.c_str(), names[i])) return int(i);
  return 99;
}

void ReadFolder(const fs::path &folder, int disc, Album &album) {
  struct stat root;
  fs_info info;
  if (lstat(folder.c_str(), &root) || !S_ISDIR(root.st_mode) ||
      fs_stat_dev(root.st_dev, &info) != B_OK || (info.flags & B_FS_IS_SHARED))
    throw std::runtime_error("Open a local album folder.");
  PinnedDirectory pinned(folder.string(), root.st_dev, root.st_ino);
  std::vector<fs::path> discs;
  fs::path artwork;
  int priority = 99;
  for (const auto &entry : fs::directory_iterator(folder)) {
    const auto &path = entry.path();
    const auto name = path.filename().string();
    struct stat st;
    if (lstat(path.c_str(), &st)) throw std::runtime_error("Album folder changed. Reopen it.");
    if (st.st_dev != root.st_dev) continue;
    if (S_ISDIR(st.st_mode) && !disc && DiscFolder(name)) discs.push_back(path);
    if (!S_ISREG(st.st_mode)) continue;
    if (IsMusicFilename(name)) {
      auto track = ReadTrack(path.string(), st, disc);
      if (album.cover.empty()) album.cover.swap(track.tags.cover);
      std::vector<uint8_t>().swap(track.tags.cover);
      album.tracks.push_back(std::move(track));
    } else if (!disc && CoverPriority(name) < priority) {
      priority = CoverPriority(name);
      artwork = path;
    }
  }
  std::sort(discs.begin(), discs.end());
  for (const auto &sub : discs) ReadFolder(sub, DiscFolder(sub.filename().string()), album);
  struct stat image;
  if (!artwork.empty() && lstat(artwork.c_str(), &image) == 0 && S_ISREG(image.st_mode)
      && image.st_size > 0 && uint64_t(image.st_size) <= Inspector::ComparisonImageLimit) {
    std::vector<uint8_t> bytes;
    try {
      ReadLocalPrefix(artwork.string(), image, size_t(image.st_size),
          [&](const char *data, size_t n) { bytes.insert(bytes.end(), data, data + n); }, {});
      album.cover = std::move(bytes);
    } catch (const std::runtime_error &) { /* Optional artwork disappeared while reading. */ }
  }
  pinned.Verify("album folder");
}
}

Album ReadAlbum(const std::string &folder) {
  if (folder.empty() || folder.front() != '/') throw std::runtime_error("Open a local album folder.");
  Album album;
  ReadFolder(folder, 0, album);
  std::sort(album.tracks.begin(), album.tracks.end(), [](const AlbumTrack &a, const AlbumTrack &b) {
    const auto &x = a.tags, &y = b.tags;
    if (x.album.empty() != y.album.empty()) return !x.album.empty();
    if (x.album != y.album) return x.album < y.album;
    if (x.disc != y.disc) return x.disc && (!y.disc || x.disc < y.disc);
    if (x.track != y.track) return x.track && (!y.track || x.track < y.track);
    const auto an = fs::path(a.source.path).filename(), bn = fs::path(b.source.path).filename();
    return an == bn ? a.source.path < b.source.path : an < bn;
  });
  return album;
}

void ExportAlbumPlaylist(const std::vector<AlbumTrack> &selected, const std::string &destination) {
  if (selected.empty()) throw std::runtime_error("Select tracks to export.");
  std::string playlist = "#EXTM3U\n";
  for (const auto &track : selected) {
    const auto &path = track.source.path;
    if (path.empty() || path.front() != '/' || path.find_first_of("\r\n") != std::string::npos ||
        !ValidPlainUtf8(path))
      throw std::runtime_error("A track path cannot be represented on one UTF-8 playlist line.");
    CheckSource(track.source);
    playlist += path + "\n";
  }
  const fs::path target(destination);
  const auto parent = target.parent_path();
  struct stat st;
  if (!target.is_absolute() || lstat(parent.c_str(), &st) || !S_ISDIR(st.st_mode))
    throw std::runtime_error("The destination folder is not available.");
  PinnedDirectory pinned(parent.string(), st.st_dev, st.st_ino);
  SaveExclusiveFile(pinned.Descriptor(), target.filename().string(), 0666, [&](int fd) {
    WriteOutputBytes(fd, playlist.data(), playlist.size());
    for (const auto &track : selected) CheckSource(track.source);
  }, [&] { pinned.Verify(); });
}
}
