// SPDX-License-Identifier: MIT
#pragma once

#include "FilesystemError.h"
#include <cerrno>
#include <cstdlib>
#include <limits.h>

namespace Listi {
inline std::string CanonicalLocalCopyPath(const std::string &path) {
  char resolved[PATH_MAX];
  if (!realpath(path.c_str(), resolved))
    throw FilesystemError(path, errno);
  return resolved;
}

// The copy worker rejects "/" as a source before checking containment.
inline bool IsCopyIntoSource(const std::string &parent, const std::string &source) {
  return parent == source || parent.compare(0, source.size() + 1, source + "/") == 0;
}
} // namespace Listi
