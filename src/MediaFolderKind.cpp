// SPDX-License-Identifier: MIT
#include "MediaFolderKind.h"
#include "AudioMetadata.h"
#include "EpubIdentity.h"
#include "MediaFolderHint.h"
#include "DirectoryFinalization.h"
#include "InspectorContent.h"
#include "VirtualFile.h"

#include <TypeConstants.h>
#include <dirent.h>
#include <fcntl.h>
#include <fs_attr.h>
#include <fs_info.h>
#include <sys/file.h>
#include <unistd.h>

#include <cerrno>
#include <cstring>
#include <memory>
#include <stdexcept>

namespace Listi {
namespace {
constexpr char kChanged[] = "The folder, its contents or its label changed. Reopen Media folder type.";

void Require(bool condition, const char *message) {
  if (!condition) throw std::runtime_error(message);
}

MediaFolderKind ReadLabel(int fd) {
  attr_info info{};
  if (fs_stat_attr(fd, kMediaFolderKindAttribute, &info) < 0) {
    if (errno == ENOENT) return MediaFolderKind::None;
    throw std::runtime_error("Cannot read the media folder attribute.");
  }
  char value[sizeof("Audiobook")];
  if (info.type != B_STRING_TYPE || info.size < 2 || info.size > off_t(sizeof(value)))
    return MediaFolderKind::Foreign;
  Require(fs_read_attr(fd, kMediaFolderKindAttribute, info.type, 0, value, info.size) == info.size,
          "Cannot read the complete media folder attribute.");
  for (auto kind : {MediaFolderKind::Music, MediaFolderKind::Podcast,
                    MediaFolderKind::Audiobook, MediaFolderKind::Video,
                    MediaFolderKind::Movies, MediaFolderKind::Series, MediaFolderKind::Ebook}) {
    const char *name = MediaFolderKindName(kind);
    if (strlen(name) + 1 == size_t(info.size) &&
        memcmp(value, name, info.size) == 0)
      return kind;
  }
  return MediaFolderKind::Foreign;
}

using Members = std::map<std::string, struct stat>;

Members ListMembers(int fd) {
  int scan = openat(fd, ".", O_RDONLY | O_DIRECTORY | O_CLOEXEC);
  DIR *stream = scan < 0 ? nullptr : fdopendir(scan);
  if (!stream) {
    if (scan >= 0) close(scan);
    throw std::runtime_error("Cannot list every member of this folder.");
  }
  std::unique_ptr<DIR, int(*)(DIR*)> directory(stream, closedir);
  Members members;
  for (;;) {
    errno = 0;
    const dirent *entry = readdir(stream);
    if (!entry) {
      Require(!errno, "Could not finish listing this folder.");
      return members;
    }
    const char *name = entry->d_name;
    if (!strcmp(name, ".") || !strcmp(name, "..")) continue;
    struct stat st{};
    Require(fstatat(fd, name, &st, AT_SYMLINK_NOFOLLOW) == 0, kChanged);
    Require(members.emplace(name, st).second, kChanged);
  }
}

void CheckSnapshot(const MediaFolderInspection &shown, const PinnedDirectory &directory) {
  const int fd = directory.Descriptor();
  auto now = ListMembers(fd);
  Require(now.size() == shown.members.size(), kChanged);
  auto original = shown.members.begin();
  for (const auto &member : now) {
    Require(member.first == original->first && SameLocalRevision(member.second, original->second), kChanged);
    ++original;
  }
  struct stat st{};
  Require(fstat(fd, &st) == 0 && SameLocalRevision(st, shown.folder), kChanged);
  Require(ReadLabel(fd) == shown.stored, kChanged);
  directory.Verify("media folder");
}

fs_info LocalBfs(dev_t device) {
  fs_info volume{};
  Require(fs_stat_dev(device, &volume) == 0 && !strcmp(volume.fsh_name, "bfs") &&
          (volume.flags & B_FS_HAS_ATTR) && !(volume.flags & B_FS_IS_SHARED),
          "Choose a local BFS folder with attribute support.");
  return volume;
}

bool WritableBfsFolder(const std::string &path, const struct stat &folder) {
  const auto volume = LocalBfs(folder.st_dev);
  return !(volume.flags & B_FS_IS_READONLY) && (folder.st_mode & 0222) &&
         access(path.c_str(), W_OK | X_OK) == 0;
}
}

const char *MediaFolderKindName(MediaFolderKind kind) {
  switch (kind) {
    case MediaFolderKind::None: return "None";
    case MediaFolderKind::Music: return "Music";
    case MediaFolderKind::Podcast: return "Podcast";
    case MediaFolderKind::Audiobook: return "Audiobook";
    case MediaFolderKind::Video: return "Video";
    case MediaFolderKind::Ebook: return "Ebook";
    case MediaFolderKind::Movies: return "Movies";
    case MediaFolderKind::Series: return "Series";
    case MediaFolderKind::Foreign: return "Unrecognized";
  }
  return "Unrecognized";
}

LocalMediaKind ClassifyLocalMediaFile(const std::string &path, const struct stat &expected) {
  struct stat named{};
  fs_info volume{};
  if (path.empty() || path.front() != '/' || !S_ISREG(expected.st_mode) ||
      fs_stat_dev(expected.st_dev, &volume) != 0 || (volume.flags & B_FS_IS_SHARED))
    return LocalMediaKind::Other;
  Require(lstat(path.c_str(), &named) == 0 && SameLocalRevision(expected, named), kChanged);
  Inspector::Input input(path);
  Require(input.MatchesNode(expected.st_dev, expected.st_ino), kChanged);
  auto kind = Inspector::ProbeInstalledReaders(input, true);
  if (kind == Inspector::Kind::Video) {
    // Haiku can expose embedded pictures as video tracks. Only override
    // the reader for audio-only formats identified from the file contents.
    const auto audio = ReadAudioMetadata(path, expected);
    if (audio.valid && audio.pictureSeen &&
        (audio.format == "MP3" || audio.format == "FLAC"))
      kind = Inspector::Kind::Audio;
  }
  Require(lstat(path.c_str(), &named) == 0 && SameLocalRevision(expected, named), kChanged);
  if (kind == Inspector::Kind::Audio) return LocalMediaKind::Audio;
  if (kind == Inspector::Kind::Video) return LocalMediaKind::Video;
  return LocalMediaKind::Other;
}

MediaFolderKind ReadStoredMediaFolderKind(int folderFd) {
  struct stat folder{};
  Require(fstat(folderFd, &folder) == 0 && S_ISDIR(folder.st_mode), "Cannot identify the scanned folder.");
  LocalBfs(folder.st_dev);
  return ReadLabel(folderFd);
}

MediaFolderInspection InspectMediaFolder(const std::string &path) {
  MediaFolderInspection result;
  const size_t last = path.find_last_not_of('/');
  result.path = last == std::string::npos ? "/" : path.substr(0, last + 1);
  Require(!path.empty() && path.front() == '/' &&
          lstat(result.path.c_str(), &result.folder) == 0 && S_ISDIR(result.folder.st_mode),
          "Choose an ordinary local folder, not a link.");
  result.writable = WritableBfsFolder(result.path, result.folder);
  PinnedDirectory pinned(result.path, result.folder.st_dev, result.folder.st_ino);
  result.stored = ReadLabel(pinned.Descriptor());
  result.members = ListMembers(pinned.Descriptor());
  size_t audio = 0, video = 0, books = 0;
  std::map<std::string, size_t> videoStems;
  std::vector<MediaFolderNames::Name> sidecars;
  bool eligible = true;
  for (const auto &[name, st] : result.members) {
    if (st.st_dev != result.folder.st_dev || !S_ISREG(st.st_mode)) {
      eligible = false;
      break;
    }
    const std::string child = (result.path == "/" ? "/" : result.path + "/") + name;
    if (IsLocalEpub(child, st)) {
      ++books;
      if (audio || video || !sidecars.empty()) { eligible = false; break; }
      continue;
    }
    if (books) { eligible = false; break; }
    LocalMediaKind kind;
    try {
      kind = ClassifyLocalMediaFile(child, st);
    } catch (const std::runtime_error &) {
      // An unreadable candidate must not qualify even as a sidecar.
      eligible = false;
      break;
    }
    MediaFolderNames::Name leaf(name);
    if (kind == LocalMediaKind::Audio) ++audio;
    else if (kind == LocalMediaKind::Video) {
      ++video;
      ++videoStems[leaf.stem];
    } else if (leaf.Sidecar()) {
      sidecars.push_back(std::move(leaf));
    } else {
      eligible = false;
      break;
    }
    if (audio && (video || !sidecars.empty())) {
      eligible = false;
      break;
    }
  }
  result.ebookCollection = eligible && books > 0;
  if (eligible && audio) result.contents = LocalMediaKind::Audio;
  if (eligible && video) {
    if (sidecars.empty()) result.contents = LocalMediaKind::Video;
    result.videoCollection = std::all_of(sidecars.begin(), sidecars.end(), [&](const auto &sidecar) {
      return !MediaFolderNames::SidecarOwner(sidecar, videoStems).empty();
    });
  }
  CheckSnapshot(result, pinned);
  return result;
}

bool MediaFolderInspection::Allows(MediaFolderKind requested) const {
  if (!writable || stored == MediaFolderKind::Foreign || requested == stored) return false;
  switch (requested) {
    case MediaFolderKind::Music:
    case MediaFolderKind::Podcast:
    case MediaFolderKind::Audiobook: return contents == LocalMediaKind::Audio;
    case MediaFolderKind::Ebook: return ebookCollection;
    case MediaFolderKind::Video: return contents == LocalMediaKind::Video;
    case MediaFolderKind::Movies:
    case MediaFolderKind::Series: return videoCollection;
    case MediaFolderKind::None: return true;
    default: return false;
  }
}

void VerifyMediaFolderInspection(const MediaFolderInspection &shown) {
  PinnedDirectory pinned(shown.path, shown.folder.st_dev, shown.folder.st_ino);
  CheckSnapshot(shown, pinned);
}

void ApplyMediaFolderKind(const MediaFolderInspection &shown, MediaFolderKind requested) {
  Require(shown.Allows(requested), "This label change is not available for this folder.");
  PinnedDirectory pinned(shown.path, shown.folder.st_dev, shown.folder.st_ino);
  const int fd = pinned.Descriptor();
  // Serialize Listi writers; other applications do not have to honor this lock.
  Require(flock(fd, LOCK_EX | LOCK_NB) == 0, "Another writer is using this folder.");
  Require(WritableBfsFolder(shown.path, shown.folder), "This folder is read-only.");
  CheckSnapshot(shown, pinned);

  if (requested == MediaFolderKind::None) {
    Require(fs_remove_attr(fd, kMediaFolderKindAttribute) == 0, "Cannot remove the media folder label.");
  } else {
    const char *value = MediaFolderKindName(requested);
    const ssize_t bytes = strlen(value) + 1;
    if (shown.stored == MediaFolderKind::None) {
      const int attr = fs_fopen_attr(fd, kMediaFolderKindAttribute, B_STRING_TYPE,
                                     O_WRONLY | O_CREAT | O_EXCL);
      Require(attr >= 0, "Cannot create the media folder label exclusively.");
      const ssize_t written = write(attr, value, bytes);
      const int closed = fs_close_attr(attr);
      Require(written == bytes && !closed, "Could not confirm the new label. Inspect before retrying.");
    } else {
      // A single offset-zero write replaces (and truncates) an existing BFS attribute.
      Require(fs_write_attr(fd, kMediaFolderKindAttribute, B_STRING_TYPE, 0, value, bytes) == bytes,
              "Could not confirm the changed label. Inspect before retrying.");
    }
  }
  Require(fsync(fd) == 0 && ReadLabel(fd) == requested,
          "The label change could not be verified. Inspect before retrying.");
  pinned.Verify("media folder");
}
}
