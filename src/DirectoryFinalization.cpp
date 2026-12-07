// SPDX-License-Identifier: MIT
#include "DirectoryFinalization.h"
#include "FilesystemError.h"
#include "RemovableCopy.h"
#include <cerrno>
#include <chrono>
#include <cstring>
#include <dirent.h>
#include <memory>
#include <fcntl.h>
#ifdef __HAIKU__
#include <Directory.h>
#include <Entry.h>
#include <Path.h>
#include <Volume.h>
#include <fs_info.h>
#include <strings.h>
#endif
#include <unistd.h>

namespace Listi {
PinnedDirectory::PinnedDirectory(const std::string &path, dev_t device,
                                 ino_t inode, bool follow)
    : path(path), device(device), inode(inode), follow(follow) {
  fd = open(path.c_str(),
            O_RDONLY | O_DIRECTORY | O_CLOEXEC | (follow ? 0 : O_NOFOLLOW));
  struct stat opened;
  if (fd < 0)
    throw FilesystemError(path, errno, device, path + ": cannot pin destination directory");
  if (fstat(fd, &opened)) {
    const int error = errno;
    close(fd);
    throw FilesystemError(path, error, device, path + ": cannot identify pinned directory");
  }
  if (!S_ISDIR(opened.st_mode) ||
      opened.st_dev != device || opened.st_ino != inode) {
    if (fd >= 0)
      close(fd);
    throw std::runtime_error(path + ": cannot pin destination directory.");
  }
}

PinnedDirectory::~PinnedDirectory() { close(fd); }

void PinnedDirectory::Verify(const char *role) const {
  struct stat now;
  if (follow ? stat(path.c_str(), &now) : lstat(path.c_str(), &now))
    throw FilesystemError(path, errno, device);
  if (!S_ISDIR(now.st_mode) || now.st_dev != device || now.st_ino != inode)
    throw std::runtime_error(path + ": " + role + " changed.");
}

bool PinnedDirectory::ContainsEntry(const std::function<bool(const char *)> &matches) const {
  // Open a fresh description so the shared pin's enumeration offset never moves.
  const int scan = openat(fd, ".", O_RDONLY | O_DIRECTORY | O_CLOEXEC);
  DIR *raw = scan < 0 ? nullptr : fdopendir(scan);
  if (!raw) {
    const int error = errno;
    if (scan >= 0)
      close(scan);
    throw FilesystemError(path, error, device, path + ": cannot inspect stored entry names");
  }
  const auto closeDirectory = [](DIR *dir) { closedir(dir); };
  std::unique_ptr<DIR, decltype(closeDirectory)> entries(raw, closeDirectory);
  errno = 0;
  while (auto *entry = readdir(entries.get())) {
    if (matches(entry->d_name))
      return true;
    errno = 0;
  }
  if (errno)
    throw FilesystemError(path, errno, device, path + ": cannot inspect stored entry names");
  return false;
}
bool PinnedDirectory::HasExactLeaf(const std::string &leaf) const {
  return ContainsEntry([&](const char *name) { return leaf == name; });
}
bool PinnedDirectory::IsEmpty() const {
  return !ContainsEntry([](const char *name) { return strcmp(name, ".") && strcmp(name, ".."); });
}
void PinnedDirectory::RequireExactLeaf(const std::string &leaf) const {
  if (!HasExactLeaf(leaf))
    throw std::runtime_error(path + "/" + leaf +
                             ": destination uses a different spelling; choose a separate name");
}

bool PinnedDirectory::SetCopyMode(mode_t mode,
                                  bool allowUnsupportedNtfs) const {
  if (!fchmod(fd, mode))
    return true;
  const int error = errno;
#ifdef __HAIKU__
  if (allowUnsupportedNtfs && error == B_UNSUPPORTED) {
    fs_info info{};
    if (!fs_stat_dev(device, &info) && !strcasecmp(info.fsh_name, "ntfs"))
      return false;
  }
#endif
  throw FilesystemError(path, error, device, path + ": cannot set directory permissions");
}

bool PinnedDirectory::Flush(const std::function<void()> &checkpoint,
                            bool allowUnsupportedNtfs) const {
  if (checkpoint)
    checkpoint();
  Verify();
  int error;
  int closeError = 0;
  bool ntfs = false;
#ifdef __HAIKU__
  fs_info info{};
  if (fs_stat_dev(device, &info))
    throw FilesystemError(path, errno, device, path + ": cannot identify volume for directory flush");
  ntfs = strcasecmp(info.fsh_name, "ntfs") == 0;
  const bool removable = strncmp(info.device_name, "/dev/disk/", 10) == 0 &&
                         ((info.flags & B_FS_IS_REMOVABLE) ||
                          strncmp(info.device_name, "/dev/disk/usb/", 14) == 0);
  if (removable) {
    std::string mount;
    {
      BDirectory root;
      BEntry entry;
      BPath location;
      if (BVolume(device).GetRootDirectory(&root) == B_OK &&
          root.GetEntry(&entry) == B_OK && entry.GetPath(&location) == B_OK)
        mount = location.Path();
    }
    auto interruption = [&](const std::string &message) {
      return RemovableCopyInterrupted(path + ": " + message, mount.empty() ? path : mount);
    };
    struct stat backing;
    auto check = [&] {
      struct stat current;
      if (stat(info.device_name, &current) ||
          backing.st_dev != current.st_dev || backing.st_ino != current.st_ino)
        throw interruption(
            "Device changed during directory flush. Durability after restart is unknown.");
      if (checkpoint)
        checkpoint();
    };
    if (stat(info.device_name, &backing))
      throw interruption(
          "Device disconnected before directory flush. Durability after restart is unknown.");
    const int worker = dup(fd);
    if (worker < 0)
      throw std::runtime_error(
          path + ": cannot duplicate directory flush descriptor.");
    try {
      error = FlushRemovableDirectory(worker, check, closeError);
    } catch (const RemovableCopyInterrupted &failure) {
      throw interruption(failure.what());
    }
    if (IsRemovableIOError(error) || IsRemovableIOError(closeError))
      throw interruption(
          "Removable directory flush failed. Durability after restart is unknown.");
  } else
#endif
    error = fsync(fd) ? errno : 0;
  // Haiku's NTFS fsync calls file_cache_sync on a null directory cache.
  // EINVAL here is not a durability acknowledgment. Do not suppress a
  // separate close error, or relax any caller that requires a real flush.
  const bool unsupported = allowUnsupportedNtfs && ntfs && !closeError &&
                           (error == EINVAL || error == ENOTSUP);
  if ((error || closeError) && !unsupported)
    throw FilesystemError(path, error ? error : closeError, device,
                          path + ": directory flush failed. Durability after restart is unknown");
  Verify();
  return !unsupported;
}

void PinnedDirectory::FlushAfterCleanup(
    const std::function<void()> &checkpoint) const {
  const auto deadline =
      std::chrono::steady_clock::now() + std::chrono::seconds(1);
  Flush([&] {
    if (checkpoint)
      checkpoint();
    if (std::chrono::steady_clock::now() >= deadline)
      throw std::runtime_error("Staging removal flush timed out.");
  });
}

bool FinalizeDirectory(const PinnedDirectory &directory,
                       const PinnedDirectory &parent,
                       const std::function<void()> &checkpoint,
                       bool allowUnsupportedNtfs) {
  parent.Verify();
  const bool directoryFlushed = directory.Flush(checkpoint, allowUnsupportedNtfs);
  const bool parentFlushed = parent.Flush(checkpoint, allowUnsupportedNtfs);
  directory.Verify();
  return directoryFlushed && parentFlushed;
}
} // namespace Listi
