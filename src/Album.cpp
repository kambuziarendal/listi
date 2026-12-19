// SPDX-License-Identifier: MIT
#include "Album.h"
#include "AudioMetadataInternal.h"
#include "AlbumArtwork.h"
#include "DirectoryFinalization.h"
#include "DisplayPathBytes.h"
#include "ExclusiveFileOutput.h"
#include "FileProperties.h"
#include "InspectorContent.h"
#include "PlainUtf8.h"
#include "PluginLoader.h"
#include <exception>
#include "VirtualFile.h"

#include <MediaFile.h>
#include <MediaTrack.h>
#include <Node.h>
#include <fs_info.h>
#include <algorithm>
#include <charconv>
#include <filesystem>
#include <map>
#include <optional>
#include <set>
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

int64_t MediaDuration(const std::string &path, const TransferControl &control) {
  control.Check();
  Inspector::Input stream(path);
  // Only probe local audio streams. A playlist renamed to .mp3 is not media to open.
  unsigned char header[12];
  if (stream.ReadAt(0, header, sizeof(header)) != sizeof(header)) return 0;
  const bool mpeg = !memcmp(header, "ID3", 3) || (header[0] == 0xff && (header[1] & 0xe0) == 0xe0);
  const bool wave = !memcmp(header, "RIFF", 4) && !memcmp(header + 8, "WAVE", 4);
  if (!mpeg && !wave && memcmp(header, "fLaC", 4) && memcmp(header, "OggS", 4) &&
      memcmp(header + 4, "ftyp", 4)) return 0;
  control.Check();
  BMediaFile file(&stream);
  if (file.InitCheck() != B_OK) return 0;
  for (int32 i = 0; i < std::min<int32>(file.CountTracks(), 128); ++i) {
    control.Check();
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

std::optional<AlbumTrack> ReadTrack(const std::string &path, const struct stat &st, int disc,
                                    bool &pictureSeen, bool &largeCover, const TransferControl &control) {
  control.Check();
  AlbumTrack track;
  track.source = {path, MusicFileStamp(st)};
  auto &tags = track.tags;
  const bool extended = IsExtendedAudioFilename(path);
  if (extended) {
    auto metadata = ReadAudioMetadata(path, st, true);
    control.Check();
    if (!metadata.valid) {
      CheckSource(track.source);
      return std::nullopt;
    }
    tags = std::move(metadata.tags);
    pictureSeen = metadata.pictureSeen;
    track.format = std::move(metadata.format);
  } else {
    track.format = !strcasecmp(fs::path(path).extension().c_str(), ".flac") ? "FLAC" : "MP3";
    if (track.format == "FLAC") {
      AudioReader::FlacStatus status;
      tags = AudioReader::ReadFlacAlbum(path, st, pictureSeen, status);
      track.flacReadError = !status.complete;
      largeCover |= status.largePicture;
    } else {
      tags = ReadAlbumTags(path, st, pictureSeen);
    }
  }
  control.Check();
  const auto chosen = RecognizedMusicTags(path, st);
  control.Check();
  track.edition = RecognizedMusicEdition(path, st);
  control.Check();
  BNode node(path.c_str());
  auto field = [&](std::string &tag, const std::string &accepted, const char *key) {
    if (!accepted.empty()) tag = accepted;
    else {
      control.Check();
      const auto stored = AttributeCell(node, key, nullptr, B_STRING_TYPE);
      if (!stored.empty()) tag = stored;
    }
  };
  field(tags.artist, chosen.artist, "Audio:Artist");
  field(tags.title, chosen.title, "Media:Title");
  field(tags.album, chosen.album, "Audio:Album");
  control.Check();
  const int storedTrack = Number(AttributeCell(node, "Audio:Track", nullptr, B_INT32_TYPE));
  if (chosen.track > 0) tags.track = chosen.track;
  else if (storedTrack > 0) tags.track = storedTrack;
  control.Check();
  const int storedYear = Number(AttributeCell(node, "Media:Year", nullptr, B_INT32_TYPE));
  if (storedYear > 0 && storedYear <= 9999) tags.year = storedYear;
  control.Check();
  const auto storedMicros = Number<int64_t>(AttributeCell(node, "Media:Length", nullptr, B_INT64_TYPE));
  if (storedMicros >= 1000) tags.durationMs = storedMicros / 1000;
  if (!tags.disc) tags.disc = disc;
  if (!tags.durationMs) tags.durationMs = MediaDuration(path, control);
  control.Check();
  CheckSource(track.source);
  return track;
}

void ReadFolder(const fs::path &folder, int disc, Album &album, bool panel,
                const TransferControl &control) {
  control.Check();
  struct stat root;
  fs_info info;
  if (lstat(folder.c_str(), &root) || !S_ISDIR(root.st_mode))
    throw std::runtime_error("Open a local album folder.");
  control.Check();
  if (fs_stat_dev(root.st_dev, &info) != B_OK || (info.flags & B_FS_IS_SHARED))
    throw std::runtime_error("Open a local album folder.");
  control.Check();
  PinnedDirectory pinned(folder.string(), root.st_dev, root.st_ino);
  std::vector<fs::path> discs;
  fs::path artwork;
  int priority = 99;
  control.Check();
  // Check before increment too: even a skipped entry can trigger another read.
  for (fs::directory_iterator it(folder), end; it != end; control.Check(), ++it) {
    control.Check();
    const auto &path = it->path();
    const auto name = path.filename().string();
    struct stat st;
    if (lstat(path.c_str(), &st)) throw std::runtime_error("Album folder changed. Reopen it.");
    control.Check();
    if (st.st_dev != root.st_dev) continue;
    if (S_ISDIR(st.st_mode) && !disc && AlbumDiscFolder(name)) discs.push_back(path);
    if (!S_ISREG(st.st_mode)) continue;
    if (panel && IsPanelFileOnly(name)) {
      AlbumTrack file;
      file.source = {path.string(), MusicFileStamp(st)};
      file.format = "File";
      album.tracks.push_back(std::move(file));
    } else if (IsMusicFilename(name) || (panel && IsPanelBook(name))) {
      bool pictureSeen;
      auto track = ReadTrack(path.string(), st, disc, pictureSeen, album.largeCover, control);
      control.Check();
      if (!track) continue;
      album.embeddedCoverCandidate |= pictureSeen;
      album.coverCandidate |= pictureSeen;
      if (album.cover.empty() && MediaPlugin()) album.cover.swap(track->tags.cover);
      std::vector<uint8_t>().swap(track->tags.cover);
      album.tracks.push_back(std::move(*track));
    } else if (!disc && AlbumCoverPriority(name) < priority) {
      album.coverCandidate = true;
      priority = AlbumCoverPriority(name);
      artwork = path;
    }
  }
  control.Check();
  std::sort(discs.begin(), discs.end());
  for (const auto &sub : discs) ReadFolder(sub, AlbumDiscFolder(sub.filename().string()), album, panel, control);
  control.Check();
  struct stat image;
  if (!artwork.empty() && lstat(artwork.c_str(), &image) == 0 && S_ISREG(image.st_mode)) {
    album.largeCover |= image.st_size > off_t(Inspector::ComparisonImageLimit);
    try {
      auto bytes = ReadCoverFile(artwork.string(), image, control);
      control.Check();
      if (!bytes.empty()) {
        album.embeddedFallback = std::move(album.cover);
        album.cover = std::move(bytes);
      }
    } catch (const std::runtime_error &) { /* Optional artwork disappeared while reading. */ }
  }
  control.Check();
  pinned.Verify("album folder");
}
}

static Album LoadAlbum(const std::string &folder, bool panel, const TransferControl &control) {
  if (folder.empty() || folder.front() != '/') throw std::runtime_error("Open a local album folder.");
  Album album;
  ReadFolder(folder, 0, album, panel, control);
  control.Check();
  std::sort(album.tracks.begin(), album.tracks.end(), [](const AlbumTrack &a, const AlbumTrack &b) {
    const auto &x = a.tags, &y = b.tags;
    if (x.album.empty() != y.album.empty()) return !x.album.empty();
    if (x.album != y.album) return x.album < y.album;
    if (x.disc != y.disc) return x.disc && (!y.disc || x.disc < y.disc);
    if (x.track != y.track) return x.track && (!y.track || x.track < y.track);
    const auto an = fs::path(a.source.path).filename(), bn = fs::path(b.source.path).filename();
    return an == bn ? a.source.path < b.source.path : an < bn;
  });
  control.Check();
  return album;
}

Album ReadAlbum(const std::string& folder) { return LoadAlbum(folder, false, {}); }
Album ReadPanelAlbum(const std::string& folder) { return LoadAlbum(folder, true, {}); }
Album ReadPanelAlbum(const std::string& folder, const TransferControl &control) {
  return LoadAlbum(folder, true, control);
}

std::string AlbumArtistStatus(const std::vector<AlbumTrack> &tracks, size_t begin, size_t end) {
  if (begin == end || tracks[begin].tags.album.empty())
    return "Album artist: not compared (album unknown)";
  const std::string *first = nullptr, *different = nullptr;
  size_t unknown = 0;
  for (size_t i = begin; i < end; ++i) {
    const auto &artist = tracks[i].tags.albumArtist;
    if (artist.empty()) ++unknown;
    else if (!first) first = &artist;
    else if (!different && artist != *first) different = &artist;
  }
  if (!first) return "Album artist: unknown";
  std::string text = "Album artist: ";
  if (different)
    text += "inconsistent (" + DisplayPathBytes(*first) + " / " + DisplayPathBytes(*different) + ")";
  else
    text += DisplayPathBytes(*first);
  if (unknown) text += "; unknown on " + std::to_string(unknown);
  return text;
}

std::string DiscNumberingStatus(const std::vector<AlbumTrack> &tracks, size_t begin, size_t end) {
  if (begin == end || tracks[begin].tags.album.empty() || !tracks[begin].tags.disc)
    return "Local numbering: not assessed (album or disc unknown)";
  int32_t previous = 0;
  size_t unknown = 0;
  std::string gaps;
  for (size_t i = begin; i < end; ++i) {
    const int32_t number = tracks[i].tags.track;
    if (number <= 0) {
      ++unknown;
      continue;
    }
    if (previous && number - previous > 1) {
      if (!gaps.empty()) gaps += ", ";
      gaps += std::to_string(previous + 1);
      if (number - previous > 2) gaps += "-" + std::to_string(number - 1);
    }
    previous = number;
  }
  if (!previous) return "Local numbering: unknown (no numbered tracks)";
  std::string text = gaps.empty() ? "No gaps between local numbers" : "Local number gaps: " + gaps;
  if (unknown) text += "; unnumbered: " + std::to_string(unknown);
  return text;
}

std::string AlbumReleaseId(const std::vector<AlbumTrack> &tracks, bool &mixed) {
  mixed = false;
  std::string id;
  for (const auto &track : tracks) {
    const auto &current = track.edition.releaseId;
    if (current.empty()) continue;
    if (!id.empty() && current != id) {
      mixed = true;
      return {};
    }
    id = current;
  }
  return id;
}

std::string CompareAlbumEdition(const std::vector<AlbumTrack> &local,
                                const AlbumEditionReply &reply) {
  bool mixed;
  const auto release = AlbumReleaseId(local, mixed);
  if (release.empty() || release != reply.releaseId)
    return "Not compared: no single matching release ID.";
  if (!reply.complete || reply.tracks.empty())
    return "Not compared: " + (reply.listStatus.empty() ? "edition track list incomplete." :
                                                         reply.listStatus);

  // A recording may occur twice on one release. Only a specific, unique
  // release-track ID at the accepted disc and position establishes presence.
  const auto *plugin = MediaPlugin();
  if (!plugin) return "Install listi_media to compare album editions.";
  std::vector<ListiEditionPositionV1> edition, selected;
  for (const auto &entry : reply.tracks)
    edition.push_back({entry.id.c_str(), entry.disc, entry.position});
  for (const auto &item : local) {
    const auto &choice = item.edition;
    // An item without the release ID cannot match any accepted track.
    selected.push_back({choice.releaseId == release ? choice.trackId.c_str() : "",
                        choice.disc, choice.position});
  }
  std::vector<unsigned char> present(edition.size());
  const auto compared = plugin->compareEdition(edition.data(), edition.size(), selected.data(),
                                                selected.size(), present.data());
  if (compared == 1) return "Not compared: ambiguous edition track list.";
  if (compared == 2)
    return "Not compared: one or more local files have no unique match to this edition.";
  if (compared != 0) return "Not compared: the media add-on could not match the edition.";
  std::string report;
  int disc = 0;
  for (size_t i = 0; i < reply.tracks.size(); ++i) {
    if (present[i]) continue;
    const auto &entry = reply.tracks[i];
    if (entry.disc != disc) {
      disc = entry.disc;
      if (!report.empty()) report += "\n";
      report += "Disc " + std::to_string(disc) + " missing locally:";
    }
    report += "\n  " + std::to_string(entry.position) + ". " + DisplayPathBytes(entry.title);
  }
  return report.empty() ? "All listed edition tracks are present locally." : report;
}

void ExportAlbumPlaylist(const std::vector<AlbumTrack> &selected, const std::string &destination) {
  if (selected.empty()) throw std::runtime_error("Select tracks to export.");
  std::string reason;
  const auto *plugin = MediaPlugin(&reason);
  if (!plugin)
    throw std::runtime_error(reason.empty() ? "Install listi_media to export playlists."
                                            : "Cannot use media add-on: " + reason);
  std::vector<const char *> paths;
  paths.reserve(selected.size());
  for (const auto &track : selected) {
    const auto &path = track.source.path;
    if (path.empty() || path.front() != '/' || path.find_first_of("\r\n") != std::string::npos ||
        !ValidPlainUtf8(path))
      throw std::runtime_error("A track path cannot be represented on one UTF-8 playlist line.");
    CheckSource(track.source);
    paths.push_back(path.c_str());
  }
  struct Output {
    std::string playlist;
    std::exception_ptr failure;
  } output;
  const auto emit = [](void *context, const char *bytes, size_t size) -> int {
    auto &output = *static_cast<Output *>(context);
    try {
      output.playlist.append(bytes, size);
      return 1;
    } catch (...) {
      output.failure = std::current_exception();
      return 0;
    }
  };
  const auto encoded = plugin->playlist(paths.data(), paths.size(), &output, emit);
  if (output.failure) std::rethrow_exception(output.failure);
  if (encoded != kListiOk) throw std::runtime_error("The media add-on could not encode the playlist.");
  const fs::path target(destination);
  const auto parent = target.parent_path();
  struct stat st;
  if (!target.is_absolute() || lstat(parent.c_str(), &st) || !S_ISDIR(st.st_mode))
    throw std::runtime_error("The destination folder is not available.");
  PinnedDirectory pinned(parent.string(), st.st_dev, st.st_ino);
  SaveExclusiveFile(pinned.Descriptor(), target.filename().string(), 0666, [&](int fd) {
    WriteOutputBytes(fd, output.playlist.data(), output.playlist.size());
    for (const auto &track : selected) CheckSource(track.source);
  }, [&] { pinned.Verify(); });
}
}
