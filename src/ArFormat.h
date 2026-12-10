// SPDX-License-Identifier: MIT
// Unix ar rules shared by the core reader and the writer add-on.
#pragma once
#include <cerrno>
#include <fcntl.h>
#include <stdexcept>
#include <string>
#include <string_view>
#include <sys/stat.h>
#include <unistd.h>

namespace Listi::ArFormat {
constexpr std::string_view kMagic = "!<arch>\n";
constexpr std::string_view kThinMagic = "!<thin>\n";
constexpr size_t kHeaderSize = 60;
constexpr size_t kMaxMembers = 200000;
constexpr size_t kMaxTableSize = 64 * 1024 * 1024;
constexpr uint64_t kMaxSize = 9999999999ULL;

inline void Require(bool condition, const std::string &message) {
  if (!condition)
    throw std::runtime_error(message);
}

struct FD {
  int value;
  ~FD() {
    if (value >= 0)
      close(value);
  }
};

inline size_t ReadAt(int fd, void *data, size_t length, off_t offset) {
  auto *bytes = static_cast<char *>(data);
  size_t have = 0;
  while (have < length) {
    const auto count = pread(fd, bytes + have, length - have, offset + have);
    if (count < 0 && errno == EINTR)
      continue;
    Require(count >= 0, "Cannot read Unix ar data.");
    if (!count)
      break;
    have += count;
  }
  return have;
}

inline void ReadExact(int fd, void *data, size_t length, off_t offset) {
  Require(ReadAt(fd, data, length, offset) == length,
          "Unix ar archive is truncated.");
}

inline bool SameState(const struct stat &a, const struct stat &b) {
  return a.st_mode == b.st_mode && a.st_dev == b.st_dev &&
         a.st_ino == b.st_ino && a.st_size == b.st_size &&
         a.st_uid == b.st_uid && a.st_gid == b.st_gid &&
         a.st_mtim.tv_sec == b.st_mtim.tv_sec &&
         a.st_mtim.tv_nsec == b.st_mtim.tv_nsec &&
         a.st_ctim.tv_sec == b.st_ctim.tv_sec &&
         a.st_ctim.tv_nsec == b.st_ctim.tv_nsec;
}

inline void VerifySame(int fd, const std::string &path, const struct stat &before) {
  struct stat opened, named;
  Require(!fstat(fd, &opened) && !lstat(path.c_str(), &named) &&
              SameState(before, opened) && SameState(before, named),
          "File changed while processing Unix ar: " + path);
}

inline bool SymbolIndex(std::string_view name) {
  return name == "/" || name == "/SYM64/" || name == "__.SYMDEF" ||
         name == "__.SYMDEF SORTED" || name == "__.SYMDEF_64" ||
         name == "__.SYMDEF_64 SORTED" || name == "__.GHS_SYMDEF" ||
         name == "__.LLVM_SYM_TAB";
}

inline bool EncodedName(const std::string &name) {
  return name.find_first_of(" \t/") != std::string::npos || name.size() > 15 ||
         name.rfind("#1/", 0) == 0;
}
} // namespace Listi::ArFormat
