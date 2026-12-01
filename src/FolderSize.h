// SPDX-License-Identifier: MIT
#pragma once

#include <atomic>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>
#include <sys/stat.h>

namespace Listi {
struct FolderSizeOmission {
  std::string path, reason;
};
struct FolderSizeCounts {
  uint64_t bytes = 0;
  uint64_t files = 0;
  uint64_t duplicateLinks = 0;
  uint64_t symlinks = 0;
  uint64_t special = 0;
  uint64_t otherVolumes = 0;
  uint64_t errors = 0;
  bool cancelled = false;

  bool Partial() const { return cancelled || otherVolumes || errors; }
};

struct FolderSizeEntry : FolderSizeCounts {
  explicit FolderSizeEntry(std::string name) : name(std::move(name)) {}

  std::string name;
  bool directory = false;
};

struct FolderSizeResult : FolderSizeCounts {
  // Immediate entries, largest known byte contribution first, then by name.
  std::vector<FolderSizeEntry> entries;
  bool rootChanged = false;
  std::vector<FolderSizeOmission> omissions;
  bool omissionsLimited = false;
};

// The original absolute path is resolved without following links. expected
// binds it to the folder already inspected by Properties.
FolderSizeResult MeasureFolderSize(const std::string &path,
                                   const struct stat &expected,
                                   const std::atomic_bool &cancel);
} // namespace Listi
