// SPDX-License-Identifier: MIT
#pragma once

#include "FileOperation.h"
#include <cstddef>
#include <memory>
#include <string>
#include <vector>

namespace Listi {
enum class ExtractionPublication;
enum class CreationPhase;
std::string OutcomeLabel(const std::string &status);

struct ReportPage {
  size_t total = 0;
  bool incomplete = false;
  std::vector<std::string> errors;
  std::vector<EntryOutcome> outcomes;
};

// One private, temporary, file-backed database per queued job. A worker
// writes it, then hands it to the report view; it isn't a recovery journal.
class JobReportStore {
public:
  static constexpr size_t kPageSize = 50;

  const std::string copyDestination;
  const NodeIdentity copyFolder;
  explicit JobReportStore(std::string destination = {}, NodeIdentity folder = {});
  static bool IsFtpToLocalCopy(const Job &);
  // Register the selection before the first network operation. Only safe display
  // identities and allowlisted outcomes may enter this report's SQLite pages.
  static std::shared_ptr<JobReportStore> ForJob(const Job &, bool captureReceipt);
  bool IsFtpDownload() const;
  bool IsExtraction() const;
  bool IsArchiveCreation() const;
  bool IsLocalMove() const;
  std::string MoveTitle() const;
  std::string MoveSummary(const std::string &jobSummary) const;
  void CreationReached(CreationPhase);
  std::string CreationSummary(bool cancelled, bool beforeStart) const;
  std::string CreationTitle() const;
  bool CanSaveReceipt() const;
  bool CanPreviewRetry() const;
  // The queue owns the outer report. Inner copies only contribute definite
  // stage evidence, never normal copy outcomes or retry/receipt authority.
  void ExtractionMember(const std::string &source, const std::string &relativeTarget,
                        const char *status);
  void ExtractionPublished(ExtractionPublication);
  std::string FinishExtraction(bool cancelled, bool beforeStart);
  std::string ExtractionTitle() const;
  void FinishFtpEntry(const std::string &source, const std::string &status);
  std::string FtpSummary(bool cancelled) const;
  ~JobReportStore();
  JobReportStore(const JobReportStore &) = delete;
  JobReportStore &operator=(const JobReportStore &) = delete;

  EntryOutcome FindOutcome(const std::string &source);
  void WriteOutcome(const EntryOutcome &entry, bool update, const std::string &selectedRoot = {});
  void AddError(const std::string &message);
  // Only a definite failure before publication may acquire a retry witness.
  void RecordRetry(const std::string &source, const std::string &destination,
                   const struct stat &revision, NodeIdentity parent);
  struct RetryWitness { std::string revision; NodeIdentity parent; };
  RetryWitness RetryFor(const EntryOutcome &) const;
  void SaveSnapshot(const std::string &path, const std::string &title, const std::string &summary, int planVersion = 0);
  static std::shared_ptr<JobReportStore> OpenSnapshot(const std::string &path,
                                                       std::string &title, std::string &summary, int planVersion = 0);
  // Written only after an observed interruption, never inferred when opening history.
  void RecordRemainder(const EntryOutcome &, const std::string &sourceRevision);
  RetryWitness RemainderFor(const EntryOutcome &) const;
  bool HasCopyRemainder() const;
  void Seal();
  bool HasUnconfirmedLocalCopy() const;
  const std::string &CopyOutcomeSummary() const;
  bool Incomplete() const;
  size_t OutcomeCount() const;
  size_t ErrorCount() const;
  ReportPage Page(size_t start, size_t limit) const;

private:
  void StoreOutcome(const EntryOutcome &, bool update);
  struct State;
  JobReportStore(std::string, NodeIdentity, std::unique_ptr<State>);
  std::unique_ptr<State> state;
};
} // namespace Listi
