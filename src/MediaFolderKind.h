// SPDX-License-Identifier: MIT
#pragma once
#include <map>
#include <string>
#include <sys/stat.h>

namespace Listi {
enum class LocalMediaKind { Other, Audio, Video };
// Probe the named, pinned regular file. No name/MIME guesses or playback.
// Changed or unreadable input raises std::runtime_error; unsupported data is Other.
LocalMediaKind ClassifyLocalMediaFile(const std::string &path, const struct stat &expected);

enum class MediaFolderKind { None, Music, Podcast, Audiobook, Video, Foreign };
inline constexpr char kMediaFolderKindAttribute[] = "Listi:MediaFolderKind";
const char *MediaFolderKindName(MediaFolderKind);

struct MediaFolderInspection {
  std::string path;
  struct stat folder{};
  LocalMediaKind contents = LocalMediaKind::Other;
  MediaFolderKind stored = MediaFolderKind::None;
  bool writable = false;
  // All direct children, including dotfiles; never descend or follow symlinks.
  std::map<std::string, struct stat> members;
  bool Allows(MediaFolderKind requested) const;
};

MediaFolderInspection InspectMediaFolder(const std::string &path);
void ApplyMediaFolderKind(const MediaFolderInspection &shown, MediaFolderKind requested);
}
