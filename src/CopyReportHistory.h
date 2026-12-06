// SPDX-License-Identifier: MIT
#pragma once
#include "JobReportStore.h"

namespace Listi {
// Holds the active-writer lease until the queue saves its final report.
class CopyPlanJournal {
public:
  ~CopyPlanJournal();
  CopyPlanJournal() = default;
  CopyPlanJournal(const CopyPlanJournal &) = delete;
  CopyPlanJournal &operator=(const CopyPlanJournal &) = delete;
  std::string Start(const Job &, const std::map<std::string, std::string> &revisions);
  void Begin(const std::string &source);
  void Confirm(const EntryOutcome &);
  void CloseWriter();
  const std::string &DirectoryPath() const { return directory; }
private:
  std::string directory;
  int owner = -1;
  struct Database;
  std::shared_ptr<Database> database;
};
std::vector<std::string> SavedCopyReports();
std::string SaveCopyReport(JobReportStore &, const std::string &title, const std::string &summary,
                           std::string &warning, const std::string &planDirectory = {});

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
