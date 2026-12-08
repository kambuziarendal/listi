// SPDX-License-Identifier: MIT
#pragma once

#include <array>
#include <atomic>
#include <ctime>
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
  uint64_t folders = 0; // Traversed subdirectories, excluding the scan root.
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
  int64_t device = -1, node = -1;
  bool oldRegularFile = false;
  uint64_t subtreeBytes = 0; // Each regular inode once within this immediate entry.

  // folders includes this entry itself once its directory has been opened.
  bool ObservedEmptyDirectory() const {
    return directory && !Partial() && folders == 1 && files == 0 &&
           !duplicateLinks && !symlinks && !special;
  }
};

struct ModificationBand {
  const char *label;
  uint64_t files = 0, bytes = 0;
};
struct ModificationAges {
  std::array<ModificationBand, 5> bands{{
      {"Under 30 days"}, {"30 to under 365 days"}, {"365 days or more"},
      {"Future date"}, {"Unknown date"}}};
  void Count(timespec modified, timespec scanTime, uint64_t bytes);
};
struct FolderSizeResult : FolderSizeCounts {
  ModificationAges ages;
  // Immediate entries, largest known byte contribution first, then by name.
  std::vector<FolderSizeEntry> entries;
  std::vector<size_t> RankedFolders() const;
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
