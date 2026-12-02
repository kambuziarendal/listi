// SPDX-License-Identifier: MIT
#pragma once
#include "DirectoryFinalization.h"
#include "FileOperation.h"
#include "UnavailableVolume.h"
#include <cerrno>
#include <cstdlib>
#include <fcntl.h>
#include <limits.h>
#include <string_view>
#include <system_error>
#include <unistd.h>

namespace Listi::ManifestFiles {
inline void Require(bool condition, const char *message) {
  if (!condition) throw std::runtime_error(message);
}
inline void SystemError(const std::string &operation) {
  throw std::system_error(errno, std::generic_category(), operation);
}
struct Descriptor {
  int fd;
  explicit Descriptor(int value) : fd(value) {}
  Descriptor(const Descriptor &) = delete;
  ~Descriptor() { if (fd >= 0) close(fd); }
};

inline void Available(const std::string &path) {
  if (InterruptedVolumes().ContainsResolved(path))
    throw std::runtime_error(kUnavailableVolumeText);
}
inline std::string Parent(const std::string &path) {
  Require(!path.empty() && path.front() == '/' && path.back() != '/' &&
              path.find('\0') == std::string::npos,
          "Choose a local file.");
  const auto slash = path.rfind('/');
  return slash == 0 ? "/" : path.substr(0, slash);
}
inline std::string Canonical(const std::string &path) {
  char resolved[PATH_MAX];
  if (!realpath(path.c_str(), resolved)) SystemError("Resolve " + path);
  return resolved;
}
inline void CheckIdentity(const struct stat &st, NodeIdentity expected) {
  if (expected.device != -1 || expected.inode != -1)
    Require(int64_t(st.st_dev) == expected.device && int64_t(st.st_ino) == expected.inode,
            "The selected entry was replaced.");
}
inline bool SameRevision(const struct stat &a, const struct stat &b) {
  return a.st_dev == b.st_dev && a.st_ino == b.st_ino && a.st_mode == b.st_mode &&
         a.st_size == b.st_size && a.st_mtim.tv_sec == b.st_mtim.tv_sec &&
         a.st_mtim.tv_nsec == b.st_mtim.tv_nsec && a.st_ctim.tv_sec == b.st_ctim.tv_sec &&
         a.st_ctim.tv_nsec == b.st_ctim.tv_nsec;
}
inline void ValidateRelative(const std::string &name) {
  Require(name.size() < PATH_MAX && name.find('\0') == std::string::npos,
          "Invalid local file path.");
  size_t start = 0;
  for (;;) {
    const auto end = name.find('/', start);
    const std::string_view part(name.data() + start,
        (end == std::string::npos ? name.size() : end) - start);
    Require(!part.empty() && part != "." && part != "..",
            "File paths must stay inside their folder.");
    if (end == std::string::npos) return;
    start = end + 1;
  }
}

// All manifest names are opened relative to the pinned root; no symlink in
// an intermediate component can redirect a verification outside that tree.
inline int OpenFile(int root, const std::string &name) {
  int parent = root;
  Descriptor folder(-1);
  size_t start = 0;
  for (;;) {
    const auto slash = name.find('/', start);
    const auto leaf = name.substr(start, slash - start);
    if (slash == std::string::npos) {
      struct stat before;
      if (fstatat(parent, leaf.c_str(), &before, AT_SYMLINK_NOFOLLOW))
        SystemError("Inspect " + name);
      Require(S_ISREG(before.st_mode), "Not a regular file (links are not followed).");
      const int file = openat(parent, leaf.c_str(), O_RDONLY | O_NONBLOCK | O_NOFOLLOW | O_CLOEXEC);
      if (file < 0) SystemError("Read " + name);
      struct stat pinned;
      if (fstat(file, &pinned) || !SameRevision(before, pinned)) {
        close(file);
        throw std::runtime_error("File changed during open.");
      }
      return file;
    }
    const int child = openat(parent, leaf.c_str(), O_RDONLY | O_NOFOLLOW | O_DIRECTORY | O_CLOEXEC);
    if (child < 0) SystemError("Open containing folder of " + name);
    if (folder.fd >= 0) close(folder.fd);
    parent = folder.fd = child;
    start = slash + 1;
  }
}
inline void CheckNamed(int root, const std::string &prefix, const std::string &name,
                const struct stat &revision) {
  Available(prefix + name);
  Descriptor current(OpenFile(root, name));
  struct stat now;
  if (fstat(current.fd, &now) || !SameRevision(revision, now))
    throw std::runtime_error("File changed during the check; run it again.");
}
struct Destination {
  std::string parent, leaf, prefix;
  struct stat folder {};
  PinnedDirectory directory;
  static struct stat Identity(const std::string &path, NodeIdentity expected) {
    Available(path);
    struct stat st;
    if (stat(path.c_str(), &st)) SystemError("Inspect " + path);
    CheckIdentity(st, expected);
    return st;
  }
  Destination(const std::string &path, NodeIdentity expected = {})
      : parent(Parent(path)), leaf(path.substr(path.rfind('/') + 1)),
        folder(Identity(parent, expected)), directory(parent, folder.st_dev, folder.st_ino, true) {
    ValidateRelative(leaf);
    prefix = Canonical(parent);
    if (prefix.back() != '/') prefix += '/';
    directory.Verify();
  }
};

} // namespace Listi::ManifestFiles
