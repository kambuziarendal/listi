// SPDX-License-Identifier: MIT
#pragma once
#include "FileEntry.h"
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <utility>
#include <stdint.h>
#include <sys/stat.h>
#include <string>
#include <vector>

namespace Listi {
enum class Action {
  Copy,
  Move,
  Delete,
  Trash,
  Restore,
  MakeDirectory,
  Rename,
  Duplicate,
  Link,
  CreateArchive,
  ExtractArchive,
  EditArchive,
  MoveArchive,
  BulkRename,
  ConvertImage,
  UndoBulkRename,
  MakeFile,
  ConvertText
};
enum class Decision { Replace, ReplaceAll, Skip, SkipAll, Abort, KeepBoth, ApplyPreview, FtpServerName, BackupReplace };
struct CopyRulePreview;
struct CopyConflict {
  std::string source, destination, proposed;
  int64_t sourceSize, destinationSize, sourceModified, destinationModified;
  bool separateOnly = false; // Never replace a prior output or merge an alias.
  std::function<void(const std::function<bool()> &, CopyRulePreview &)> preview;
  std::function<void(CopyRulePreview &)> applyPreview;
  bool offerBackup = false;
  std::string verifiedBackup = {}; // Nonempty only for the separate publication decision.
};
struct NodeIdentity {
  int32_t device = -1;
  int64_t inode = -1;
};
struct BulkRenameGuard {
  std::string contents, rootStamp;
};
class PreviewPinBudget;
struct LocalHistoryPins;
struct LocalHistoryRow {
  std::string source, target, priorStamp;
  NodeIdentity sourceIdentity, sourceParent, targetParent;
  BulkRenameGuard guard;
  std::shared_ptr<LocalHistoryPins> pins;
};
struct LocalHistoryStep {
  std::vector<LocalHistoryRow> rows;
};
// Call only with a worker-confirmed successor of this exact earlier revision.
bool RebindLocalHistorySource(LocalHistoryRow &, const BulkRenameGuard &);
std::shared_ptr<PreviewPinBudget> TakeFileHistoryBudget(const LocalHistoryStep &);

struct RestoreTarget {
  std::string path;
  NodeIdentity parent;
};
struct Job {
  Action action = Action::Copy;
  std::vector<std::string> sources;
  std::string destination;
  // Optional identity guards for operations frozen from the system clipboard or a drop.
  std::map<std::string, NodeIdentity> expectedSources;
  // Archive set fingerprints captured before destination/password questions.
  std::map<std::string, std::string> expectedArchiveSets;
  NodeIdentity expectedDestination;
  int64_t tag = 0;
  // Only Duplicate/Link use an explicit leaf name, always without replacement.
  std::string entryName;
  bool relativeLink = true;
  // Selected Translation Kit output for ConvertImage.
  uint32_t imageFormat = 0;
  std::string imageMime;
  // In-process only: fixed names and source revisions from the drop preview.
  std::string imageExtension;
  std::map<std::string, std::string> imageRevisions;
  int textOption = -1; // Explicit in-process source/target encoding and line-ending choice.
  std::map<std::string, std::string> textRevisions;
  std::string archiveFormat = "zip";
  int archiveLevel = 6;
  // A process-local handle, never the password itself. Jobs cannot survive an
  // application restart with this handle, which is intentional.
  uint64_t archivePasswordToken = 0;
  bool archiveEncryptNames = false;
  // EditArchive uses destination as the local archive, sources as local entries
  // to add, archivePath as the internal destination folder, and archiveRemove
  // as normalized member paths without a leading slash.
  std::string archivePath;
  // Explicit unused sibling for a rebuilt archive; destination remains the original.
  std::string archiveOutputLeaf;
  std::vector<std::string> archiveRemove;
  std::vector<std::string> archiveFolders;
  std::map<std::string, std::string> archiveRenames;
  // BulkRename maps each frozen source to its previewed leaf (also unchanged).
  std::map<std::string, std::string> bulkNames;
  // Tag-derived names must still match their metadata when the queue runs.
  std::optional<std::string> bulkMusicTemplate;
  // Snapshot of each previewed source revision; checked again before mutation.
  std::map<std::string, std::string> bulkSourceStamps;
  // Undo guards are worker-owned; never supplied by a submitted BMessage.
  std::map<std::string, BulkRenameGuard> bulkFingerprints;
  std::string
      destinationFolder; // Captured parent for rename/new-folder questions.
  // Internal, never decoded from UI messages: a staged copy for an archive
  // move must not follow a destination merge into another mounted volume.
  bool copyForArchiveMove = false;
  // In-process guard for cross-window Copy, never decoded from messages.
  std::function<void()> checkDestinationWindow;
  // For confirmed Trash restores, bind the previewed original paths as well as the entries.
  std::map<std::string, RestoreTarget> restoreTargets;
  // Metadata from the selected pane row, not a later lookup at the same URL.
  std::map<std::string, FileEntry> expectedRemoteSources;
  // Identity of the displayed network destination. An empty identity denotes
  // a provider without stable IDs; older or non-panel jobs have no snapshot.
  std::optional<std::string> displayedRemoteDestination;
  // Other half of a mixed Tracker paste. Both jobs are queued in-process.
  std::map<std::string, NodeIdentity> siblingPasteSources;
  // Internal publisher: the source is a private adapter download, not a local selection.
  bool adapterStage = false;
  // Process-local inverse, never accepted from a scripting/clipboard message.
  std::shared_ptr<LocalHistoryStep> localHistory;
  // Process-local: reviewed missing-name copies, never decoded from UI messages.
  std::map<std::string, struct stat> resumeSources;
};
class JobReportStore;
struct EntryOutcome;
struct Hooks {
  std::function<bool()> proceed;
  std::function<void(const std::string &, uint64_t)> progress;
  std::function<Decision(const std::string &)> conflict;
  std::function<void(const std::string &, const std::string &)> fileDone;
  std::function<void(const std::string &, const std::string &)> fileFailed;
  // Observed during the real operation. The UI must not probe a remote server
  // solely for a progress estimate.
  std::function<void(const std::string &, uint64_t)> fileSize;
  bool privateStaging = false;
  // Only the archive rebuilder can consume a member in its pinned private tree.
  std::function<void(const std::string &, const struct stat &)> discardStagedMember;
  // Optional disk-backed detail stream owned by the operation queue.
  std::shared_ptr<JobReportStore> report;
  std::function<std::string(const std::map<std::string, std::string> &)> saveCopyPlan;
  std::function<void(const std::string &)> beginPlannedRoot;
  std::function<void(const EntryOutcome &)> confirmPlannedRoot;
  // Only for regular-file collisions in a user-facing local copy.
  std::function<Decision(const CopyConflict &)> copyConflict;
  // Offered only by ordinary Copy, never Move or private staging.
  std::function<bool(const std::string &, const std::string &)> confirmFatCopy;
  // Only for a selected BFS file going to attribute-less FAT. Consent applies
  // to this copy, never to retiring the source or to other selected files.
  std::function<bool(const std::string &, const std::string &, const std::string &)> confirmFatMoveCopy;
  // Outlives private staging, whose temporary file is NOT the only input.
  std::function<void(const std::string &, const struct stat &)> checkOverwrite;
  bool captureReceipt = false;
  bool captureFileHistory = false;
  // Called only after a verified first change when the normal pin pool was full.
  std::function<std::shared_ptr<PreviewPinBudget>()> reclaimFileHistoryBudget;
  // Optional monotonic microseconds, excluding queue pauses and user decisions.
  std::function<int64_t()> activeCopyClock;
  // One explicit naming decision for this exact FTP destination; never a generic Replace.
  std::function<Decision(const std::string &requested)> chooseFtpUploadName;
  // Called immediately before copying a regular file payload, after pinning
  // its staging mount. -1 excludes a shared endpoint from local telemetry.
  std::function<void(int32_t)> beginCopyPayload;
  // Always use PublishNewFile (copy-and-verify) even when a same-volume BFS
  // rename would otherwise suffice. Enables byte verification of the staging
  // file against the published destination for quality-assurance workflows.
  bool strictCopy = false;
};
enum class Publication { NotAttempted, Unknown, Published };
struct UploadVerification {
  // Accepted upload length, not a count of unacknowledged partial writes.
  std::optional<uint64_t> bytesWritten;
  bool destinationSizeChecked = false;
  bool contentVerified = false;
  Publication publication = Publication::NotAttempted;
  bool sourceRetained = true; // Network uploads are copies, never deletions.
  std::vector<std::string> recoveryPaths;
};
struct EntryOutcome {
  std::string source, destination, status, detail;
  std::optional<UploadVerification> upload;
  std::string deliveredSha256, deliveredRevision;
};
struct Result {
  int completed = 0, skipped = 0;
  bool cancelled = false;
  // Preserve the durable plan separately when a stage was cleared but the
  // corresponding receipt commit returned no trustworthy acknowledgement.
  bool copyPlanUnconfirmed = false;
  bool copyLimitations = false;
  int recoverableMoves = 0, copiedInsteadOfMoved = 0;
  std::vector<std::string> errors;
  std::vector<std::pair<std::string, std::string>> completedRoots;
  // A cancelled local move left a complete copy and removed no source entries.
  std::optional<std::pair<std::string, std::string>> retainedMoveCopy;
  // Selected roots and individual entries visited during a non-atomic transfer.
  std::vector<EntryOutcome> outcomes;
  std::optional<Job> bulkRenameUndo;
  std::shared_ptr<LocalHistoryStep> localHistoryUndo;
  bool bulkRenameRecoveryNeeded = false;
  std::string bulkRenameRejectedSource; // One identified source row failed read-only validation.
  bool bulkRenameTargetsRejected = false; // Target checks refused this plan before any mutation.
  bool localHistoryConsumed = false; // A capture may have changed the replay identity.
  // Do not reread this folder automatically after a removable transfer lost it.
  std::string interruptedCopyFolder;
  // The compact notice names one stage; the job report records every path.
  std::string firstUnconfirmedStage;
  // For EditArchive, identifies the verified output under its published name.
  std::string publishedArchiveVersion;
  int partialDeletions = 0;
  int unconfirmedDeletions = 0;
  bool NeedsRecoveryAttention() const {
    return bulkRenameRecoveryNeeded || unconfirmedDeletions || partialDeletions ||
           partialCopies;
  }
  int partialCopies = 0; // Selected folders changed but not fully copied.
  // Only verified regular-file deliveries on the frozen destination mount.
  int64_t deliveredCopyBytes = 0, activeCopyUsecs = 0;
  bool unusableCopyTiming = false;
  bool fat32PreflightBlocked = false; // Whole local selection stopped before staging.
};
Result Run(const Job &, const Hooks &);
struct PartialCopyReview;
Result RunPartialCopy(const PartialCopyReview &, const Hooks &);
std::string Join(const std::string &, const std::string &);
std::string Leaf(const std::string &);
int SelfTest();
} // namespace Listi
