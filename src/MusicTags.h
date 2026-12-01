// SPDX-License-Identifier: MIT
#pragma once

#include <cstdint>
#include <string>
#include <sys/stat.h>

namespace Listi {
struct MusicTags {
  std::string artist, title, album;
  int32_t track = 0;
};

// Formats for which Listi reads embedded metadata without external tools.
bool IsMusicFilename(const std::string &path);
// Never follows a symlink or returns metadata from a different file snapshot.
MusicTags ReadMusicTags(const std::string &path, const struct stat &expected);
}
