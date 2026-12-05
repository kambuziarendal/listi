// SPDX-License-Identifier: MIT
#pragma once
#include "VirtualFile.h"
#include <sys/stat.h>

namespace Listi {
constexpr uint32_t kFindDuplicates = 'dupf';
enum class DuplicateMode { Contents, ExactName, Size };
struct DuplicateFile {
  std::string path;
  struct stat revision;
  std::string attributeComparison, xmpComparison;
};
struct DuplicateReview {
  std::vector<std::vector<DuplicateFile>> groups;
  size_t skipped = 0;
  std::string firstIssue;
  DuplicateMode mode = DuplicateMode::Contents;
};

DuplicateReview ReviewDuplicates(const std::vector<std::string> &folders, const TransferControl & = {},
                                 DuplicateMode mode = DuplicateMode::Contents);
void OpenDuplicateReview(const std::string &current);
bool DuplicateReviewBusy();
}
