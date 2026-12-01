// SPDX-License-Identifier: MIT
#pragma once
#include <cstdint>
#include <stdexcept>
#include <string>
#include <sys/stat.h>

namespace Listi {
struct SelectionDocument {
  std::string path;
  int64_t device, inode, size, modified;

  struct stat Inspect() const {
    struct stat actual{};
    if (path.empty() || path.front() != '/' || lstat(path.c_str(), &actual) != 0 ||
        !S_ISREG(actual.st_mode) || int64_t(actual.st_dev) != device ||
        int64_t(actual.st_ino) != inode || actual.st_size != size || actual.st_mtime != modified)
      throw std::runtime_error("Select unchanged local regular files. Refresh the panel: " + path);
    return actual;
  }
};
}
