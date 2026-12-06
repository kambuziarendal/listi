// SPDX-License-Identifier: MIT
#pragma once
#include "LocalCopyCheckpoint.h"
#include "PartialResumeSpace.h"
#include <atomic>
#include <memory>
#include <optional>
class BMessage;
#include <string>
#include <sys/stat.h>

namespace Listi {
enum class RecoveryPhase { Intent, Writing, Ready, Publishing, Published };
struct PartialCopyReview {
  std::string record, recordRevision, source, stage, destination, stageRevision;
  struct stat sourceIdentity{}, stageIdentity{}, parentIdentity{};
  CopyCheckpointWitness checkpoint;
  BfsCopySpace space;
};
class RecoveryRecord {
public:
  RecoveryRecord(const std::string &kind, const std::string &path,
                 const struct stat &identity, const std::string &inventory = {});
  // Reserve the record before creating the object. The unique record ID is
  // also used in the stage name; stage creation must still be exclusive.
  RecoveryRecord(const std::string &kind, const std::string &folder,
                 const std::string &prefix, const std::string &source,
                 const std::string &destination, const std::string &inventory = {},
                 const std::string &copyPlanId = {});
  ~RecoveryRecord();
  explicit RecoveryRecord(const PartialCopyReview &);
  RecoveryRecord(const RecoveryRecord &) = delete;
  const std::string &Stage() const { return stage; }
  void Advance(RecoveryPhase next, const struct stat *bound = nullptr);
  void PrepareCopyPublication();
  void SaveCopyCheckpoint(const CopyCheckpointWitness &);
  void ConfirmCopyCheckpoint(const PartialCopyReview &);
  void NoteFailure(bool cancelled) noexcept;
  void Retire();
private:
  void SavePhase(RecoveryPhase next);
  void AppendPlannedPhase(RecoveryPhase next);
  int Reserve(const std::string &directory, bool keepDescriptor = false);
  void Save();
  std::unique_ptr<BMessage> message;
  std::string path, stage;
  struct stat identity{}, inventoryIdentity{};
  RecoveryPhase phase = RecoveryPhase::Intent;
  off_t logSize = 0;
  std::string logDigest;
};
enum class RecoveryReview { JournalOnly, CheckLocalPaths };
std::string ReviewRecovery(const std::string &inventory, RecoveryReview mode,
                           const std::atomic<bool> *closed = nullptr,
                           std::optional<PartialCopyReview> *partial = nullptr);
} // namespace Listi
