// SPDX-License-Identifier: MIT
#pragma once
#include "VirtualFile.h"
#include <sys/stat.h>

namespace Listi {
constexpr uint32_t kFindDuplicates = 'dupf';
struct DuplicateFile {
  std::string path;
  struct stat revision;
};
struct DuplicateReview {
  std::vector<std::vector<DuplicateFile>> groups;
  size_t skipped = 0;
  std::string firstIssue;
};

DuplicateReview ReviewDuplicates(const std::vector<std::string> &folders, const TransferControl & = {});
void OpenDuplicateReview(const std::string &current);
bool DuplicateReviewBusy();
}
