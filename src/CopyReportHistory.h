// SPDX-License-Identifier: MIT
#pragma once
#include "JobReportStore.h"

namespace Listi {
std::vector<std::string> SavedCopyReports();
std::string SaveCopyReport(JobReportStore &, const std::string &title, const std::string &summary,
                           std::string &warning);

struct CopyRetry {
  std::string source, destination, root;
  JobReportStore::RetryWitness witness;
  NodeIdentity rootIdentity;
  // No opens for writing: preview, confirmation and worker share the same guards.
  struct stat Check(bool requireMissing) const;
  Job Prepare(const struct stat &checkedSource) const;
};
struct CopyRemainderPreview {
  std::vector<CopyRetry> eligible;
  std::string description;
};
CopyRemainderPreview ReviewCopyRemainder(const JobReportStore &);
Job PrepareCopyRemainder(const std::vector<CopyRetry> &);
}
