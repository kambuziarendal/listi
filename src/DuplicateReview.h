// SPDX-License-Identifier: MIT
#pragma once
#include "VirtualFile.h"
#include <sys/stat.h>

namespace Listi {
constexpr uint32_t kFindDuplicates = 'dupf';
enum class DuplicateMode { Contents, ExactName, Size };
enum class XmpFinding { NotExamined, Missing, Present, Unverified };
struct DuplicateFile {
  std::string path;
  struct stat revision;
  std::string attributeComparison, xmpComparison;
  XmpFinding xmpFinding = XmpFinding::NotExamined;
};
struct DuplicateReview {
  std::vector<std::vector<DuplicateFile>> groups;
  size_t skipped = 0;
  std::string firstIssue;
  DuplicateMode mode = DuplicateMode::Contents;
};

DuplicateReview ReviewDuplicates(const std::vector<std::string> &folders, const TransferControl & = {},
                                 DuplicateMode mode = DuplicateMode::Contents);
std::string ReviewArchiveCoverage(const std::vector<std::string> &folders, const TransferControl &,
                                  std::string *fullReport = nullptr);
void SaveArchiveCoverage(const std::string &folder, const std::string &leaf, const std::string &report);
void OpenDuplicateReview(const std::string &current);
bool DuplicateReviewBusy();
}
