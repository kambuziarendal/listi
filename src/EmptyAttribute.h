// SPDX-License-Identifier: MIT
#pragma once
#include <cstdint>
#include <cerrno>
#include <unistd.h>
#include <fcntl.h>
#include <fs_attr.h>
#include <stdexcept>
#include <string>

namespace Listi {
// A zero-byte write need not create an attribute on BFS. On the pinned output,
// materialize an inode-backed attribute, truncate it, and check its typed header.
inline status_t MaterializeEmptyAttribute(int fd, const char *name, uint32_t type,
                                         bool exclusive) {
  static constexpr char seed[16 * 1024] = {};
  const int output = fs_fopen_attr(fd, name, type, O_CREAT | O_WRONLY | (exclusive ? O_EXCL : 0));
  if (output < 0)
    return errno;
  const ssize_t count = write(output, seed, sizeof(seed));
  const status_t writeStatus = count < 0 ? errno : count == sizeof(seed) ? B_OK : B_ERROR;
  const int closed = fs_close_attr(output);
  if (writeStatus != B_OK)
    return writeStatus;
  if (closed != 0)
    return errno;
  const int attribute = fs_fopen_attr(fd, name, type, O_WRONLY | O_TRUNC);
  if (attribute < 0 || fs_close_attr(attribute) != 0)
    return errno;
  attr_info restored{};
  if (fs_stat_attr(fd, name, &restored) != 0)
    return errno;
  return restored.type == type && restored.size == 0 ? B_OK : B_BAD_DATA;
}

inline void RestoreEmptyAttribute(int fd, const char *name, uint32_t type) {
  if (MaterializeEmptyAttribute(fd, name, type, false) != B_OK)
    throw std::runtime_error(std::string("Cannot restore empty BFS attribute: ") + name);
}

inline status_t RestoreNewEmptyAttribute(int fd, const char *name, uint32_t type) {
  return MaterializeEmptyAttribute(fd, name, type, true);
}
}
