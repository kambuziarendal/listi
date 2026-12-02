// SPDX-License-Identifier: MIT
#pragma once

#include <cstdint>
#include <string>
#include <sys/stat.h>
#include <vector>

namespace Listi {
struct MusicTags {
  std::string artist, title, album;
  int32_t track = 0;
  int32_t disc = 0, year = 0;
  int64_t durationMs = 0;
  std::vector<uint8_t> cover{};
  std::string albumArtist{};
  std::string date{};
};

// Match a MusicTags field to its interoperable Tracker attribute name.
std::string MusicValue(const MusicTags &tags, const char *key);

// Local music file types offered by the music views and actions.
bool IsMusicFilename(const std::string &path);
// Never follows a symlink or returns metadata from a different file snapshot.
MusicTags ReadMusicTags(const std::string &path, const struct stat &expected);
// Album lookup also reads bounded embedded artwork and known track duration.
MusicTags ReadAlbumTags(const std::string &path, const struct stat &expected);
// ID3 and FLAC readers, also used for ID3-prefixed AAC. Does not dispatch by extension.
MusicTags ReadLegacyAlbumTags(const std::string &path, const struct stat &expected, bool &pictureSeen);
// Also report a detected picture block/frame too large or malformed to load.
MusicTags ReadAlbumTags(const std::string &path, const struct stat &expected, bool &pictureSeen);
}
