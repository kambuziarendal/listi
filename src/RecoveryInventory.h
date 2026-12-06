// SPDX-License-Identifier: MIT
#pragma once
#include "LocalCopyCheckpoint.h"
#include "PartialResumeSpace.h"
#include <atomic>
#include <memory>
#include <optional>
class BMessage;
#include <string>
#include <vector>
#include <sys/stat.h>

namespace Listi {
enum class RecoveryPhase { Intent, Writing, Ready, Publishing, Published };
struct PartialCopyReview {
  std::string record, recordRevision, source, stage, destination, stageRevision;
  struct stat sourceIdentity{}, stageIdentity{}, parentIdentity{};
  CopyCheckpointWitness checkpoint;
  BfsCopySpace space;
};
// Only a durably retired segment is transferable to a later root. Outstanding
// records are owned by the recovery inventory, not by the final copy report.
class CopyJournalSlot {
public:
  CopyJournalSlot() = default;
  CopyJournalSlot(const CopyJournalSlot &) = delete;
  CopyJournalSlot &operator=(const CopyJournalSlot &) = delete;
  bool AwaitingReceipt(const std::string &source) const;
  void ConfirmReceipt(const std::string &source);
  void Close();
private:
  friend class RecoveryRecord;
  struct Idle {
    std::string path, stage, digest, source;
    struct stat record, inventory;
    off_t size;
    bool fixed;
    bool confirmed = false;
  };
  std::optional<Idle> idle;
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
                 const std::string &copyPlanId = {}, CopyJournalSlot *slot = nullptr);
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
  void AppendSegmentFrame();
  void AppendChecked(std::vector<char>, const std::string &digest);
  CopyJournalSlot *slot = nullptr;
  int Reserve(const std::string &directory, bool keepDescriptor = false);
  void Save();
  std::unique_ptr<BMessage> message;
  std::string path, stage;
  struct stat identity{}, inventoryIdentity{};
  RecoveryPhase phase = RecoveryPhase::Intent;
  off_t logSize = 0;
  bool fixedSegment = false;
  std::string logDigest;
};
enum class RecoveryReview { JournalOnly, CheckLocalPaths };
std::string ReviewRecovery(const std::string &inventory, RecoveryReview mode,
                           const std::atomic<bool> *closed = nullptr,
                           std::optional<PartialCopyReview> *partial = nullptr);
} // namespace Listi
