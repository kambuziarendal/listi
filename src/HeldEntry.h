// SPDX-License-Identifier: MIT
#pragma once
#include "DirectoryFinalization.h"
#include "NamespaceOutcome.h"
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dirent.h>
#include <fcntl.h>
#include <memory>
#include <stdexcept>
#include <string>
#include <sys/stat.h>
#include <unistd.h>

namespace Listi {
// A stat followed by unlink/rename of a public leaf is not conditional on
// that stat. Take the leaf into an empty, private namespace first. If the
// object actually acquired is different, leave it there for recovery. Never
// attempt to restore by renaming over a newly occupied public name.
class HeldEntry {
public:
  enum class Access { Private, PublicReadOnlyFatFile, VisibleBackup, BackupOriginal };
  HeldEntry(int parent, const std::string &folder, const std::string &name,
            const std::string &recoveryFolder = {}, Access access = Access::Private)
      : parent(parent), parentPath(folder), leaf(name), path(recoveryFolder) {
    const bool publicFile = access == Access::PublicReadOnlyFatFile;
    if (path.empty()) {
      // Native FAT rejects leading dots and supplies mount-wide permissions.
      // A publicly readable file may be held under its existing source parent
      // in an owner-writable directory. Other users must never be able to
      // replace the captured name. All other callers still require mode 0700.
      const char *pattern = access == Access::BackupOriginal ? "Original-XXXXXX" :
                            access == Access::VisibleBackup ? "Listi backup-XXXXXX" :
                            publicFile ? "Listi-held-XXXXXX" : ".listi-held-XXXXXX";
      path = folder + (folder.back() == '/' ? "" : "/") + pattern;
      if (!mkdtemp(path.data()))
        Error("Cannot reserve a private recovery directory");
    } else if (mkdir(path.c_str(), 0700))
      Error("Cannot reserve a private recovery directory");
    nameInParent = path.substr(path.rfind('/') + 1);
    fd = openat(parent, nameInParent.c_str(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    struct stat named;
    if (fd < 0 || fstat(fd, &directory) || lstat(path.c_str(), &named) ||
        !SameNode(named, directory) || directory.st_uid != geteuid() ||
        (directory.st_mode & (publicFile ? 0022 : 0077))) {
      if (fd >= 0)
        close(fd);
      throw std::runtime_error("Cannot confirm a private recovery directory; check " + path);
    }
  }
  HeldEntry(const HeldEntry &) = delete;
  HeldEntry &operator=(const HeldEntry &) = delete;
  ~HeldEntry() {
    // Only remove an empty holder, never its contents. In particular an
    // exception half way through publication must leave the original intact.
    if (!occupied && StillNamed())
      unlinkat(parent, nameInParent.c_str(), AT_REMOVEDIR);
    close(fd);
  }
  int DirectoryDescriptor() const { return fd; }
  const std::string &DirectoryPath() const { return path; }
  bool HasEntry() const { return occupied; }
  std::string Location() const { return path + "/" + leaf; }
  void Take(const struct stat &expected, bool *uncertainCapture = nullptr, int sourceDirectory = -1) {
    const int from = sourceDirectory >= 0 ? sourceDirectory : parent;
    if (sourceDirectory >= 0 && !S_ISREG(expected.st_mode))
      throw std::logic_error("Only ordinary files can be captured from a different directory.");
    if (S_ISDIR(expected.st_mode))
      CheckEmptyDirectory();
    struct stat current;
    if (!StillNamed() || fstatat(from, leaf.c_str(), &current, AT_SYMLINK_NOFOLLOW) ||
        !SameRevision(expected, current, true))
      throw std::runtime_error(leaf + ": entry changed before capture; not removed");
    if (renameat(from, leaf.c_str(), fd, leaf.c_str())) {
      if (uncertainCapture) *uncertainCapture = NamespaceOutcomeUncertain(errno);
      Error("Cannot move selected entry to recovery");
    }
    occupied = true;
    // Moving the directory entry may change ctime. Bind the new revision only
    // if identity, type, ownership, size, links and mtime still match.
    if (fstatat(fd, leaf.c_str(), &held, AT_SYMLINK_NOFOLLOW) ||
        !SameRevision(expected, held, false))
      throw std::runtime_error("Entry changed during capture. Inspect " + Location());
  }
  // Only replacement publication needs a separately durable backup before
  // writing new bytes. Permanent deletion has no durability requirement for
  // the held name, and need not sync twice per child.
  void Flush(const std::function<void()> &checkpoint) const {
    struct stat parentStat;
    if (fstat(parent, &parentStat))
      Error("Cannot identify recovery parent");
    PinnedDirectory holder(path, directory.st_dev, directory.st_ino);
    PinnedDirectory outer(parentPath, parentStat.st_dev, parentStat.st_ino, true);
    holder.Flush(checkpoint);
    outer.Flush(checkpoint);
  }
  void Discard() {
    struct stat current;
    if (!occupied || !StillNamed() || fstatat(fd, leaf.c_str(), &current, AT_SYMLINK_NOFOLLOW) ||
        !SameRevision(held, current, true))
      throw std::runtime_error("Recovery entry changed; inspect " + Location());
    if (unlinkat(fd, leaf.c_str(), S_ISDIR(held.st_mode) ? AT_REMOVEDIR : 0))
      Error("Could not remove captured entry; inspect " + Location());
    occupied = false;
  }
private:
  void CheckEmptyDirectory() const {
    // A new child may have arrived since enumeration. If it is already
    // visible, do not displace the folder; a later arrival is still safe
    // because Discard only uses AT_REMOVEDIR, never recursive traversal.
    const int child = openat(parent, leaf.c_str(), O_RDONLY | O_NOFOLLOW | O_DIRECTORY);
    DIR *raw = child >= 0 ? fdopendir(child) : nullptr;
    if (!raw) {
      if (child >= 0)
        close(child);
      Error("Cannot inspect source directory " + leaf);
    }
    const auto closeDirectory = [](DIR *directory) { closedir(directory); };
    std::unique_ptr<DIR, decltype(closeDirectory)> entries(raw, closeDirectory);
    errno = 0;
    while (auto *entry = readdir(raw)) {
      if (strcmp(entry->d_name, ".") && strcmp(entry->d_name, ".."))
        throw std::runtime_error(leaf + ": directory no longer empty; not removed");
    }
    if (errno)
      Error("Cannot finish inspecting source directory " + leaf);
  }
  static bool SameNode(const struct stat &a, const struct stat &b) {
    return a.st_dev == b.st_dev && a.st_ino == b.st_ino;
  }
  static bool SameRevision(const struct stat &a, const struct stat &b, bool ctime) {
    return SameNode(a, b) && a.st_mode == b.st_mode && a.st_uid == b.st_uid &&
        a.st_gid == b.st_gid && a.st_nlink == b.st_nlink && a.st_size == b.st_size &&
        a.st_mtim.tv_sec == b.st_mtim.tv_sec && a.st_mtim.tv_nsec == b.st_mtim.tv_nsec &&
        (!ctime || (a.st_ctim.tv_sec == b.st_ctim.tv_sec && a.st_ctim.tv_nsec == b.st_ctim.tv_nsec));
  }
  bool StillNamed() const {
    struct stat st;
    return !fstatat(parent, nameInParent.c_str(), &st, AT_SYMLINK_NOFOLLOW) && SameNode(st, directory);
  }
  [[noreturn]] void Error(const std::string &message) const {
    throw std::runtime_error(message + ": " + strerror(errno) + " (" + path + ")");
  }
  int parent, fd = -1;
  std::string parentPath, leaf, path, nameInParent;
  struct stat directory{}, held{};
  bool occupied = false;
};
}
