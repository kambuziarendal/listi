// SPDX-License-Identifier: MIT
// Host entry point for the byte-only local checkpoint profile. Linux procfs
// lets linkat publish the verified open inode without a replace-by-name race.
#include "LocalCopyCheckpoint.h"
#include <charconv>
#include <cerrno>
#include <fcntl.h>
#include <iostream>
#include <stdexcept>
#include <system_error>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>

namespace {
struct File {
  int fd;
  File(const char *path, int flags) : fd(open(path, flags | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC, 0600)) {
    if (fd < 0) throw std::system_error(errno, std::generic_category(), path);
  }
  ~File() { close(fd); }
  File(const File &) = delete;
};
}

int main(int argc, char **argv) {
  try {
    const std::string action = argc > 1 ? argv[1] : "";
    const bool create = action == "checkpoint" && argc == 5;
    if (!create && !(action == "resume" && argc == 6))
      throw std::runtime_error("Use checkpoint SOURCE PART OFFSET or resume SOURCE PART DEST TICKET.");
    File source(argv[2], O_RDONLY);
    File part(argv[3], create ? O_RDWR | O_CREAT | O_EXCL : O_RDWR);
    if (flock(part.fd, LOCK_EX | LOCK_NB))
      throw std::runtime_error("Copy part is busy or cannot be locked.");
    if (create) {
      std::string value(argv[4]);
      off_t offset = 0;
      auto parsed = std::from_chars(value.data(), value.data() + value.size(), offset);
      if (parsed.ec != std::errc() || parsed.ptr != value.data() + value.size())
        throw std::runtime_error("Invalid checkpoint offset.");
      std::cout << Listi::WriteCopyCheckpoint(source.fd, part.fd, offset) << '\n';
    } else {
      struct stat existing{};
      if (!lstat(argv[4], &existing) || errno != ENOENT)
        throw std::runtime_error("Destination occupied or unavailable.");
      auto counts = Listi::FinishCopyCheckpoint(source.fd, part.fd, argv[5]);
      const auto inode = "/proc/self/fd/" + std::to_string(part.fd);
      if (linkat(AT_FDCWD, inode.c_str(), AT_FDCWD, argv[4], AT_SYMLINK_FOLLOW))
        throw std::system_error(errno, std::generic_category(), "Verified part retained; publication failed");
      std::cout << "payload_bytes=" << counts.payloadBytes
                << " verification_bytes=" << counts.verificationBytes << '\n';
    }
  } catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 1;
  }
}
