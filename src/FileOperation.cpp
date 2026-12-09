// SPDX-License-Identifier: MIT
#include "FileOperation.h"
#include "LocalCopyPaths.h"
#include "LocalFileHistory.h"
#include "FilesystemError.h"
#include "EmptyAttribute.h"
#include "MountedVolumeScope.h"
#include "FileRevisionKey.h"
#include "Fat32CopyCheck.h"
#include "Sha256.h"
#include "DeferredCopy.h"
#include "CopyRulePreview.h"
#include "ComparedCopyJob.h"
#include "TransferCommand.h"
#include "UnavailableVolume.h"
#include "JobReportStore.h"
#include "BulkRename.h"
#include "DirectoryFinalization.h"
#include "ArchiveVolumes.h"
#include "ArchiveJobChecks.h"
#include "ArchiveJobs.h"
#include "ImageConvert.h"
#include "TextConvert.h"
#include "NamedEntry.h"
#include "LeafName.h"
#include "JobSnapshot.h"
#include "MoveVolume.h"
#include "NamespaceOutcome.h"
#include "RemovableCopy.h"
#include "StagingSpace.h"
#include "PartialResumeSpace.h"
#include "BfsCopySpace.h"
#include "RecoveryInventory.h"
#include "HeldEntry.h"
#include "VerifiedBfsBackup.h"
#include "Trash.h"
#include "VirtualFile.h"
#include <Directory.h>
#include <Entry.h>
#include <Node.h>
#include <MimeType.h>
#include <Path.h>
#include <Volume.h>
#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <dirent.h>
#include <errno.h>
#include <exception>
#include <fcntl.h>
#include <fs_attr.h>
#include <fs_info.h>
#include <limits.h>
#include <map>
#include <memory>
#include <stdexcept>
#include <set>
#include <strings.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>
#include <utility>

namespace Listi {
Result RunVirtual(const Job &, const Hooks &);

std::string Join(const std::string &a, const std::string &b) {
  return a + (a.empty() || a.back() == '/' ? "" : "/") + b;
}
std::string Leaf(const std::string &p) {
  auto n = p.find_last_of('/');
  return n == std::string::npos ? p : p.substr(n + 1);
}
namespace {
struct FD {
  int n;
  explicit FD(int n) : n(n) {}
  ~FD() {
    if (n >= 0)
      close(n);
  }
};
using Dir = std::unique_ptr<DIR, decltype(&closedir)>;
void Fail(const std::string &p, dev_t device = -1, const char *detail = nullptr) {
  const int error = errno;
  throw FilesystemError(p, error, device, detail ? p + ": " + detail : p);
}
void CheckHardError(const std::string &path, int error, dev_t device = -1) {
  if (IsRemovableIOError(error))
    throw FilesystemError(path, error, device);
}
bool Within(const std::string &path, const std::string &root) {
  return !root.empty() && (path == root ||
      (path.size() > root.size() && path.compare(0, root.size(), root) == 0 &&
       path[root.size()] == '/'));
}
dirent *NextEntry(DIR *directory, const std::string &path) {
  errno = 0;
  auto entry = readdir(directory);
  if (!entry && errno)
    Fail(path);
  return entry;
}
bool Exists(const std::string &p, struct stat *st = nullptr) {
  struct stat local;
  if (lstat(p.c_str(), st ? st : &local) == 0)
    return true;
  if (errno == ENOENT)
    return false;
  Fail(p);
  return false;
}
// A rule approval is consumed before staging. If it becomes stale, retry
// the original conflict without that approval after discarding the private stage.
struct StaleKeepBoth : std::runtime_error {
  StaleKeepBoth() : std::runtime_error("Keep-both preview is no longer current.") {}
};
using KeptMatch = std::optional<CopyRuleMatch>;

struct Runner {
  const Hooks &h;
  const struct stat *comparedFile = nullptr;
  const DeferredCopy *deferred = nullptr;
  const PartialCopyReview *partialCopy = nullptr;
  const ComparedReplacement *replacement = nullptr;
  const std::string *newFileDigest = nullptr;
  bool skipAll = false, replaceStagedMembers = false;
  Result result;
  const Job *guardedJob = nullptr;
  std::set<dev_t> approvedFatVolumes;
  std::string guardedSource;
  std::map<std::string, size_t> outcomeIndex;
  struct BackingDevice {
    std::string path, mount, folder;
    NodeIdentity node;
    bool watchable = false, removable = false, ntfs = false, fat = false, attributes = false;
    bool extSource = false, localBfs = false, fixedLocalBfs = false;
    bool writableExt = false, readOnlyExfat = false, shared = false, userland = false, fuseExfat = false;
  };
  std::map<dev_t, BackingDevice> backingDevices;
  std::string interruptedFolder;
  bool alreadySuspended = false;
  void CheckDevice(dev_t volume, const std::string &folder) {
    if (InterruptedVolumes().ContainsDevice(volume) || InterruptedVolumes().Contains(folder)) {
      alreadySuspended = true;
      throw RemovableCopyInterrupted(folder + ": " + kUnavailableVolumeText, folder);
    }
    auto it = backingDevices.find(volume);
    if (it == backingDevices.end()) {
      fs_info info{};
      if (fs_stat_dev(volume, &info))
        throw std::runtime_error(folder + ": volume is no longer available.");
      BackingDevice backing;
      backing.folder = folder;
      backing.shared = (info.flags & B_FS_IS_SHARED) != 0;
      backing.ntfs = strcasecmp(info.fsh_name, "ntfs") == 0;
      backing.fat = strcasecmp(info.fsh_name, "fat") == 0;
      backing.attributes = (info.flags & B_FS_HAS_ATTR) != 0;
      backing.userland = strcasecmp(info.fsh_name, "userlandfs") == 0;
      backing.fuseExfat = backing.userland &&
          !strcmp(info.volume_name, "fuse-exfat Volume") && !backing.attributes;
      backing.readOnlyExfat = (info.flags & B_FS_IS_READONLY) &&
          strcasecmp(info.fsh_name, "exfat") == 0;
      backing.writableExt = !(info.flags & B_FS_IS_READONLY) &&
          (!strcasecmp(info.fsh_name, "ext2") ||
           !strcasecmp(info.fsh_name, "ext3") ||
           !strcasecmp(info.fsh_name, "ext4"));
      backing.extSource = !strcasecmp(info.fsh_name, "ext2") ||
          !strcasecmp(info.fsh_name, "ext3") || !strcasecmp(info.fsh_name, "ext4") ||
          !strcmp(info.fsh_name, "ext_priv5");
      backing.localBfs = !strcmp(info.fsh_name, "bfs") && !(info.flags & B_FS_IS_SHARED);
      backing.fixedLocalBfs = IsFixedLocalBfs(info);
      if (strncmp(info.device_name, "/dev/disk/", 10) == 0) {
        backing.path = info.device_name;
        backing.removable = (info.flags & B_FS_IS_REMOVABLE) ||
                            backing.path.rfind("/dev/disk/usb/", 0) == 0;
      }
      backing.watchable = IsWatchableVolume(info);
      if (backing.watchable)
        backing.mount = CaptureMountRoot(volume);
      it = backingDevices.emplace(volume, std::move(backing)).first;
    }
    auto &backing = it->second;
    if (backing.path.empty())
      return; // No independently addressable device was supplied by this mount.
    // A disconnected BFS volume can still report successful stat and fsync
    // calls against cached files. Check the backing device in devfs instead.
    struct stat st;
    if (stat(backing.path.c_str(), &st) ||
        (backing.node.device >= 0 &&
         (backing.node.device != st.st_dev || backing.node.inode != st.st_ino))) {
      const auto message = folder +
          ": device disconnected or changed. Transfer not confirmed; "
          "check both volumes after reconnecting.";
      if (backing.removable) {
        interruptedFolder = backing.mount.empty() ? folder : backing.mount;
        InterruptedVolumes().Block(interruptedFolder, volume);
        throw RemovableCopyInterrupted(message, interruptedFolder);
      }
      throw std::runtime_error(message);
    }
    backing.node = {st.st_dev, st.st_ino};
  }
  void CheckRemovableFailure(const std::runtime_error &failure) {
    const auto *error = dynamic_cast<const FilesystemError *>(&failure);
    if (error) {
      if (!IsRemovableIOError(error->error))
        return;
      // Prefer the actual descriptor's volume. For pathname-only errors use
      // the most specific previously captured scope, never stat the failed path.
      auto owner = backingDevices.end();
      if (error->device >= 0) {
        owner = backingDevices.find(error->device);
      } else {
        size_t longest = 0;
        for (auto it = backingDevices.begin(); it != backingDevices.end(); ++it) {
          const auto &scope = it->second;
          for (const auto *root : {&scope.mount, &scope.folder}) {
            if (root->size() > longest && Within(error->path, *root)) {
              owner = it;
              longest = root->size();
            }
          }
        }
      }
      if (owner != backingDevices.end() && owner->second.watchable) {
        const auto &root = owner->second.mount;
        // If mount-root capture failed, only the known failing endpoint and
        // its actual volume ID are evidence, not its parent or a devfs guess.
        const auto &affected = root.empty() ? error->path : root;
        InterruptedVolumes().Block(affected, owner->first);
        result.interruptedCopyFolder = affected;
        throw RemovableCopyInterrupted(error->what(), affected);
      }
      return;
    }
    for (const auto &[volume, backing] : backingDevices) {
      if (backing.removable)
        CheckDevice(volume, backing.mount.empty() ? backing.folder : backing.mount);
    }
  }
  void CheckDestinationDevice(dev_t volume) {
    CheckDevice(volume, guardedJob->destination);
  }
  bool PlainCopy() const {
    return guardedJob->action == Action::Copy && !deferCompletion &&
           !guardedJob->copyForArchiveMove && !h.privateStaging;
  }
  bool ExtToBfsCopy(dev_t source, dev_t destination) const {
    return PlainCopy() && backingDevices.at(source).extSource &&
        backingDevices.at(destination).localBfs;
  }
  bool FatCopy(dev_t volume) const {
    return PlainCopy() && backingDevices.at(volume).fat;
  }
  dev_t fat32Destination = -1;
  bool CheckFat32Selection(const Job &job) {
    if (!PlainCopy() || comparedFile || job.adapterStage) return true;
    dev_t volume = job.expectedDestination.device;
    if (volume < 0) {
      struct stat target;
      if (stat(job.destination.c_str(), &target) || !S_ISDIR(target.st_mode)) return true;
      volume = target.st_dev;
    }
    fs_info info;
    if (fs_stat_dev(volume, &info) || strcasecmp(info.fsh_name, "fat")) return true;
    CheckDestinationDevice(volume);
    const auto &backing = backingDevices.at(volume);
    if (backing.path != info.device_name || !ConfirmFat32(info, backing.node)) return true;
    struct stat root;
    if (stat(job.destination.c_str(), &root) || root.st_dev != volume ||
        (job.expectedDestination.device >= 0 && root.st_ino != job.expectedDestination.inode))
      throw std::runtime_error("Selected destination changed before the FAT32 compatibility check.");
    PinnedDirectory destination(job.destination, root.st_dev, root.st_ino, true);
    fat32Destination = volume;
    const auto report = [&](const auto &src, const auto &dst, const char *status, const auto &detail) {
      result.fat32PreflightBlocked = true;
      auto &row = Outcome(src, dst);
      row.status = status;
      row.detail = detail;
      AddError(detail);
      if (h.fileFailed) h.fileFailed(src, detail);
    };
    CheckFat32CopySelection(job, volume, [&] { Check(); }, report);
    destination.Verify();
    CheckDestinationDevice(volume);
    return !result.fat32PreflightBlocked;
  }
  void CheckFat32File(const std::string &source, const std::string &target,
                      const struct stat &file, dev_t volume) {
    if (fat32Destination < 0 || volume != fat32Destination || !S_ISREG(file.st_mode) ||
        file.st_size <= kFat32FileLimit) return;
    Outcome(source, target).status = "incompatible";
    throw std::runtime_error(Fat32SizeProblem(source, file.st_size));
  }
  bool NtfsCopy(dev_t volume) const {
    return PlainCopy() && backingDevices.at(volume).ntfs;
  }
  bool FlushDestination(const PinnedDirectory &directory, dev_t volume,
                        bool cleanup = false, bool allowUnsupportedNtfs = false) {
    const auto &backing = backingDevices.at(volume);
    const auto previous = interruptedFolder;
    if (backing.removable)
      interruptedFolder = backing.mount.empty() ? guardedJob->destination
                                                 : backing.mount;
    bool flushed = true;
    if (cleanup)
      directory.FlushAfterCleanup([&] { CheckDestinationDevice(volume); });
    else
      flushed = directory.Flush([&] {
        CheckDestinationDevice(volume);
        Check();
      }, allowUnsupportedNtfs);
    interruptedFolder = previous;
    return flushed;
  }
  void CheckSourceDevice(dev_t volume) {
    CheckDevice(volume, guardedSource);
  }
  bool RecordingMove() const { return h.report && h.report->IsLocalMove(); }
  size_t mutations = 0, uncertainMoveMutations = 0;
  void NoteUncertainMoveMutation(const std::string &source, const std::string &destination, int error) {
    if (RecordingMove() && NamespaceOutcomeUncertain(error)) {
      ++uncertainMoveMutations;
      Outcome(source, destination).status = "not confirmed";
    }
  }
  std::optional<EntryOutcome> pendingOutcome;
  void FlushOutcome() {
    if (pendingOutcome) {
      h.report->WriteOutcome(*pendingOutcome, true);
      pendingOutcome.reset();
    }
  }
  std::string UnconfirmedStage(const std::string &stage) {
    if (result.firstUnconfirmedStage.empty())
      result.firstUnconfirmedStage = stage;
    return "Temporary file may remain: " + stage;
  }
  void AddError(const std::string &error) {
    if (h.report)
      h.report->AddError(error);
    else
      result.errors.push_back(error);
  }
  EntryOutcome &Outcome(const std::string &src, const std::string &dst = {}) {
    if (h.report) {
      if (!pendingOutcome || pendingOutcome->source != src) {
        FlushOutcome();
        pendingOutcome = h.report->FindOutcome(src);
      }
      if (!dst.empty())
        pendingOutcome->destination = dst;
      return *pendingOutcome;
    }
    auto index = outcomeIndex.emplace(src, result.outcomes.size());
    if (index.second)
      result.outcomes.push_back({src, dst, "unprocessed", {}});
    auto &row = result.outcomes[index.first->second];
    if (!dst.empty())
      row.destination = dst;
    return row;
  }
  void Problem(const std::string &src, const std::string &error) {
    auto &row = Outcome(src);
    if (row.status == "unprocessed")
      row.status = "failed";
    // A partial operation may already identify an affected final name
    // and recovery stage. Preserve that evidence as the error unwinds
    // through both the per-entry and per-selection report paths.
    const bool recoveryDetail = row.status == "partial" ||
        row.status == "published-flush-failed" || row.status == "published-recovery-pending";
    if (!recoveryDetail || row.detail.empty())
      row.detail = error;
    else if (row.detail.find(error) == std::string::npos)
      row.detail += " " + error;
  }
  void Removed(const std::string &src) {
    Outcome(src).status = deferCompletion ? "moved" : "completed";
    // A selected folder may still exist after some of its children have
    // been removed. Don't report that its original tree is intact.
    std::string parent = src;
    while (parent != guardedSource) {
      const auto slash = parent.rfind('/');
      if (slash == std::string::npos)
        break;
      parent.resize(slash);
      Outcome(parent).status = "partial";
    }
  }
  struct CopyDirectory {
    std::string source, destination;
    struct stat original, target;
    int expandedDirectory = -1;
  };
  using DirectoryStack = std::vector<CopyDirectory>;
  DirectoryStack copyDirectories;
  // The active stack protects ancestors; claims also survive returning from
  // a sibling or starting the next selected root.
  std::map<std::pair<dev_t, ino_t>, std::string> directoryClaims;
  using NodeKey = std::pair<dev_t, ino_t>;
  std::map<NodeKey, std::string> publishedFiles;
  std::set<NodeKey> selectedTransferRoots;
  std::map<std::string, CopyPairRevision> previewRoots;
  CopyRuleMatches approvedMatches;
  std::map<std::string, std::string> resumeWitnesses;
  size_t startedRoots = 0;
  std::string copyPlanId;
  CopyJournalSlot reusableJournal;
  void SaveInterruptedRemainder(const Job &job) {
    if (resumeWitnesses.empty() || (!result.cancelled && result.interruptedCopyFolder.empty())) return;
    std::map<std::string, size_t> targetCounts;
    for (const auto &source : job.sources) ++targetCounts[Leaf(source)];
    for (size_t i = 0; i < job.sources.size(); ++i) {
      const auto &source = job.sources[i];
      const auto witness = resumeWitnesses.find(source);
      if (witness == resumeWitnesses.end() || targetCounts[Leaf(source)] != 1) continue;
      const auto row = h.report->FindOutcome(source);
      if (row.destination != Join(job.destination, Leaf(source))) continue;
      if (row.status == "copied" || row.status == "failed" || (row.status == "unprocessed" && i >= startedRoots))
        h.report->RecordRemainder(row, witness->second);
    }
  }
  void GuardTransferSelection(const Job &job) {
    if (job.action != Action::Copy && job.action != Action::Move)
      return;
    if (InterruptedVolumes().ContainsResolved(job.destination))
      throw RemovableCopyInterrupted(job.destination + ": " + kUnavailableVolumeText, job.destination);
    if (job.expectedDestination.device >= 0)
      CheckDestinationDevice(job.expectedDestination.device);
    else {
      struct stat destination;
      if (stat(job.destination.c_str(), &destination))
        Fail(job.destination);
      CheckDestinationDevice(destination.st_dev);
    }
    std::vector<std::string> available;
    const bool mixedPaste = !job.siblingPasteSources.empty();
    auto protect = [&](const std::string &path, const NodeIdentity *frozen) {
      if (InterruptedVolumes().ContainsResolved(path))
        throw RemovableCopyInterrupted(path + ": " + kUnavailableVolumeText, path);
      if (frozen)
        CheckDevice(frozen->device, path);
      Check();
      struct stat st;
      if (lstat(path.c_str(), &st) == 0) {
        if (!frozen)
          CheckDevice(st.st_dev, path);
        if (mixedPaste && (!frozen || st.st_dev != frozen->device || st.st_ino != frozen->inode))
          throw std::runtime_error("The clipboard selection changed: " + path);
        selectedTransferRoots.emplace(st.st_dev, st.st_ino);
        available.push_back(path);
        if (h.report && PlainCopy() && !job.adapterStage && !deferred && !comparedFile &&
            !mixedPaste && job.expectedDestination.device >= 0 && S_ISREG(st.st_mode) &&
            (!frozen || (st.st_dev == frozen->device && st.st_ino == frozen->inode))) {
          const auto prior = job.resumeSources.find(path);
          if (job.resumeSources.empty() || (prior != job.resumeSources.end() && SameEntry(prior->second, st)))
            resumeWitnesses.emplace(path, FileRevisionKey(st));
        }
      } else if (mixedPaste || (errno != ENOENT && errno != ENOTDIR)) {
        Fail(path);
      }
      // Ordinary jobs still report missing roots individually in Execute().
      if (frozen)
        selectedTransferRoots.emplace(frozen->device, frozen->inode);
    };
    for (const auto &path : job.sources) {
      const auto frozen = job.expectedSources.find(path);
      protect(path, frozen == job.expectedSources.end() ? nullptr : &frozen->second);
      if (job.action == Action::Copy && h.copyConflict && !job.copyForArchiveMove && !h.privateStaging) {
        auto &pair = previewRoots[path];
        lstat(path.c_str(), &pair.source);
        lstat(Join(job.destination, Leaf(path)).c_str(), &pair.destination);
      }
    }
    for (const auto &[path, frozen] : job.siblingPasteSources)
      protect(path, &frozen);
    if (!available.empty())
      CheckTransferOutputTrees(available, job.destination, h.proceed);
  }
  static NodeKey Key(const struct stat &node) { return {node.st_dev, node.st_ino}; }
  std::string DirectoryConflict(const struct stat &node, const std::string &src,
                                const std::string &dst, const PinnedDirectory &parent) const {
    const auto prior = directoryClaims.find(Key(node));
    if (prior != directoryClaims.end() && prior->second != src)
      return dst + ": already used by source folder " + prior->second;
    if (!parent.HasExactLeaf(Leaf(dst)))
      return dst + ": destination folder uses a different spelling";
    return {};
  }
  void GuardDirectories() const {
    for (const auto &directory : copyDirectories) {
      struct stat now;
      if (lstat(directory.destination.c_str(), &now))
        Fail(directory.destination, directory.target.st_dev);
      if (!S_ISDIR(now.st_mode) ||
          Key(now) != Key(directory.target))
        throw std::runtime_error(directory.destination + ": destination folder changed during copy");
    }
  }
  void GuardSourceDirectories() {
    for (const auto &directory : copyDirectories) {
      struct stat now;
      if (lstat(directory.source.c_str(), &now)) {
        CheckHardError(directory.source, errno, directory.original.st_dev);
      } else if (SameEntry(directory.original, now)) {
        continue;
      }
      const auto reason = directory.source + ": source folder changed during copy";
      // Only the innermost new folder can have received its final mode.
      // Restrict that same open inode, never a replacement or a merge target.
      const auto &current = copyDirectories.back();
      if (current.expandedDirectory >= 0) {
        struct stat mode;
        if (fstat(current.expandedDirectory, &mode) ||
            fchmod(current.expandedDirectory, mode.st_mode & 0700) ||
            fstat(current.expandedDirectory, &mode) || (mode.st_mode & 0077))
          throw std::runtime_error(reason + "; could not confirm private access on " +
                                   current.destination + ". Check its permissions.");
      }
      throw std::runtime_error(reason);
    }
  }
  void Guard() {
    GuardDirectories();
    GuardSourceDirectories();
    if (!guardedJob)
      return;
    ArchiveJobChecks::VerifyArchiveSets(*guardedJob);
    struct stat st;
    if (!guardedJob->expectedSources.empty()) {
      auto expected = guardedJob->expectedSources.find(guardedSource);
      bool matches = false;
      if (expected != guardedJob->expectedSources.end()) {
        if (lstat(guardedSource.c_str(), &st))
          CheckHardError(guardedSource, errno, expected->second.device);
        else
          matches = st.st_dev == expected->second.device && st.st_ino == expected->second.inode;
      }
      if (!matches)
        throw std::runtime_error(guardedSource +
                                 ": selected source changed; left untouched");
    }
    const auto &destination = guardedJob->expectedDestination;
    const auto &path = guardedJob->destinationFolder.empty()
                           ? guardedJob->destination
                           : guardedJob->destinationFolder;
    if (destination.device >= 0) {
      bool matches = false;
      if (stat(path.c_str(), &st))
        CheckHardError(path, errno, destination.device);
      else
        matches = S_ISDIR(st.st_mode) && st.st_dev == destination.device && st.st_ino == destination.inode;
      if (!matches)
        throw std::runtime_error("Selected destination changed; operation stopped.");
    }
    if (!guardedJob->resumeSources.empty() && comparedFile &&
        (lstat(guardedSource.c_str(), &st) || !SameEntry(st, *comparedFile)))
      throw std::runtime_error(guardedSource + ": source changed since resume preview.");
    if (guardedJob->checkDestinationWindow)
      guardedJob->checkDestinationWindow();
  }

  bool deferCompletion = false, recoverableMove = false;
  // Per selected root, never inherited by another item in a mixed Move.
  bool fatFileMove = false, copyInstead = false;
  std::string sourceMime;
  void OfferFatCopy(const std::string &src, const std::string &dst, const char *attribute) {
    if (!h.confirmFatMoveCopy)
      throw std::runtime_error(src + ": FAT cannot preserve " + attribute + ". Original retained.");
    if (!h.confirmFatMoveCopy(src, dst, attribute))
      throw Cancelled();
    Check();
    CheckDestinationDevice(guardedJob->expectedDestination.device);
    Guard();
    copyInstead = true;
  }
  bool FinalMimeMatches(int fd, const std::string &dst, dev_t device) {
    attr_info info{};
    if (fs_stat_attr(fd, "BEOS:TYPE", &info)) {
      if (errno == B_UNSUPPORTED || errno == B_ENTRY_NOT_FOUND || errno == B_NAME_NOT_FOUND ||
          errno == ENOENT || errno == ENODATA || errno == ENOATTR ||
          errno == EOPNOTSUPP || errno == ENOTSUP)
        return false;
      Fail(dst, device, "cannot verify final BEOS:TYPE");
    }
    if (info.type != B_MIME_STRING_TYPE || info.size != off_t(sourceMime.size()))
      return false;
    char bytes[B_MIME_TYPE_LENGTH];
    const auto n = fs_read_attr(fd, "BEOS:TYPE", info.type, 0, bytes, info.size);
    if (n < 0) Fail(dst, device, "cannot read final BEOS:TYPE");
    if (n != info.size)
      throw std::runtime_error(dst + ": incomplete final BEOS:TYPE read; original retained.");
    return !memcmp(bytes, sourceMime.data(), n);
  }
  bool ProbeFatName(const PinnedDirectory &parent, const std::string &stage,
                    const std::string &destination, dev_t device) {
    // Never reserve, unlink or otherwise disturb a user-visible final name
    // just to probe it. A filename-derived type (including 8.3 alias effects)
    // is only provisional here; VerifyCopy checks the real delivered inode.
    const int outer = parent.Descriptor();
    const auto directory = Leaf(stage) + ".probe";
    const auto leaf = Leaf(destination);
    const auto path = stage + ".probe";
    parent.Verify();
    if (mkdirat(outer, directory.c_str(), 0700)) Fail(path, device);
    bool matches = false;
    std::exception_ptr readFailure;
    try {
      FD dir(openat(outer, directory.c_str(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC));
      struct stat folder, current;
      if (dir.n < 0 || fstat(dir.n, &folder) ||
          fstatat(outer, directory.c_str(), &current, AT_SYMLINK_NOFOLLOW))
        Fail(path, device);
      if (folder.st_dev != device || Key(folder) != Key(current))
        throw std::runtime_error(path + ": probe folder changed; inspect before retry.");
      // Nothing private is stored here: only an empty file named like the proposed output.
      const auto probe = Join(path, leaf);
      FD file(openat(dir.n, leaf.c_str(), O_CREAT | O_EXCL | O_RDWR | O_NOFOLLOW | O_CLOEXEC, 0600));
      if (file.n < 0) {
        const int error = errno;
        if (IsRemovableIOError(error) || error == EEXIST) throw FilesystemError(probe, error, device);
        readFailure = std::make_exception_ptr(FilesystemError(probe, error, device));
      } else {
        struct stat owned;
        if (fstat(file.n, &owned)) Fail(probe, device);
        try {
          matches = FinalMimeMatches(file.n, probe, device);
        } catch (const std::runtime_error &failure) {
          const auto *error = dynamic_cast<const FilesystemError *>(&failure);
          if (error && IsRemovableIOError(error->error)) throw;
          readFailure = std::current_exception();
        }
        if (close(std::exchange(file.n, -1))) Fail(probe, device);
        if (fstatat(dir.n, leaf.c_str(), &current, AT_SYMLINK_NOFOLLOW)) Fail(probe, device);
        if (!SameEntry(owned, current))
          throw std::runtime_error(probe + ": probe file changed; left untouched.");
        if (unlinkat(dir.n, leaf.c_str(), 0)) Fail(probe, device);
      }
      parent.Verify();
      if (fstatat(outer, directory.c_str(), &current, AT_SYMLINK_NOFOLLOW)) Fail(path, device);
      if (Key(folder) != Key(current)) throw std::runtime_error(path + ": probe folder changed.");
      if (unlinkat(outer, directory.c_str(), AT_REMOVEDIR)) Fail(path, device);
    } catch (...) {
      UnconfirmedStage(path);
      if (readFailure) {
        try { std::rethrow_exception(readFailure); }
        catch (const std::exception &original) { AddError(original.what()); }
      }
      throw;
    }
    if (readFailure) std::rethrow_exception(readFailure);
    return matches;
  }
  // A same-volume merge or replacement can end in unlink, unlike Copy or
  // a cross-volume move that keeps the intact original in its volume's Trash.
  bool UnlinksMoveSource() const { return deferCompletion && !recoverableMove; }
  static bool SameOwner(const struct stat &a, const struct stat &b) {
    return a.st_uid == b.st_uid && a.st_gid == b.st_gid;
  }
  void SetMoveOwner(int fd, const struct stat &source, const std::string &path) {
    if (!UnlinksMoveSource() && !(deferCompletion && S_ISDIR(source.st_mode)))
      return;
    struct stat current;
    if (fstat(fd, &current) ||
        (!SameOwner(source, current) && fchown(fd, source.st_uid, source.st_gid)))
      Fail(path, -1, "cannot preserve move ownership");
  }
  void VerifyMoveMetadata(const struct stat &source, const struct stat &target,
                          const std::string &path) {
    const auto backing = backingDevices.find(target.st_dev);
    const bool ntfsMove = deferCompletion && backing != backingDevices.end() && backing->second.ntfs;
    if (!ntfsMove && !UnlinksMoveSource() && !(deferCompletion && S_ISDIR(source.st_mode)))
      return;
    if (!SameOwner(source, target))
      throw std::runtime_error(path + ": move ownership differs; source retained");
    if ((source.st_mode ^ target.st_mode) & 07777) {
      char modes[64];
      snprintf(modes, sizeof(modes), "source %04o, destination %04o",
               unsigned(source.st_mode & 07777), unsigned(target.st_mode & 07777));
      throw std::runtime_error(path + ": move permissions differ (" + modes +
                               "); source retained");
    }
  }
  struct CopiedEntry {
    std::string destination;
    struct stat committed;
  };
  std::map<std::string, CopiedEntry> copied;
  void Done(const std::string &src, const std::string &dst,
            const struct stat &expected) {
    ++mutations;
    CheckDestinationDevice(expected.st_dev);
    struct stat committed;
    if (lstat(dst.c_str(), &committed))
      Fail(dst, expected.st_dev);
    if (expected.st_dev != committed.st_dev ||
        expected.st_ino != committed.st_ino || expected.st_mode != committed.st_mode ||
        expected.st_size != committed.st_size ||
        expected.st_mtim.tv_sec != committed.st_mtim.tv_sec ||
        expected.st_mtim.tv_nsec != committed.st_mtim.tv_nsec)
      throw std::runtime_error(dst + ": committed destination moved or changed");
    Outcome(src, dst).status = deferCompletion ? "source-retained" : "copied";
    if (deferCompletion) {
      copied.emplace(src, CopiedEntry{dst, committed});
    } else if (h.fileDone && !reusableJournal.AwaitingReceipt(src))
      h.fileDone(src, dst);
  }
  void Check() {
    if (h.proceed && !h.proceed())
      throw Cancelled();
    GuardDirectories();
  }
  void Tick(const std::string &p, uint64_t n = 0) {
    Check();
    if (h.progress)
      h.progress(p, n);
  }
  bool AttributeDirectoryUnsupported(int fd, const std::string &path) {
    // BNode collapses open_attr_dir failures into B_FILE_ERROR. Probe the
    // opened inode to distinguish missing support from a genuine failure.
    DIR *directory = fs_fopen_attr_dir(fd);
    if (!directory) {
      if (errno == B_UNSUPPORTED)
        return true;
      Fail(path);
    }
    if (fs_close_attr_dir(directory))
      Fail(path);
    return false;
  }
  bool NtfsAttributesUnavailable(int fd, dev_t volume, const std::string &path) {
    return NtfsCopy(volume) && !backingDevices.at(volume).attributes &&
        AttributeDirectoryUnsupported(fd, path);
  }
  void CopyNotice(const std::string &src, const char *notice) {
    auto &detail = Outcome(src).detail;
    if (!detail.empty())
      detail += " ";
    detail += notice;
    result.copyLimitations = true;
  }
  void Attributes(const std::string &src, const std::string &dst,
                  bool verifyMerge = false, int destinationFD = -1,
                  dev_t destinationVolume = -1, BNode *pinnedSource = nullptr,
                  bool restoreEmptyOnNewBfs = false) {
    const bool destinationAttributesUnavailable = destinationFD >= 0 &&
        destinationVolume >= 0 &&
        NtfsAttributesUnavailable(destinationFD, destinationVolume, dst);
    const bool fatDestination =
        destinationFD >= 0 && destinationVolume >= 0 && FatCopy(destinationVolume);
    const dev_t fatVolume = fatDestination ? destinationVolume : -1;
    const bool allowExtOmission = destinationVolume >= 0 && PlainCopy() &&
        backingDevices.at(destinationVolume).writableExt;
    BNode localSource, to;
    if (!pinnedSource)
      localSource.SetTo(src.c_str());
    BNode &from = pinnedSource ? *pinnedSource : localSource;
    if (destinationFD < 0)
      to.SetTo(dst.c_str());
    char name[B_ATTR_NAME_LENGTH];
    CheckHardError(src, from.InitCheck());
    if (destinationFD < 0)
      CheckHardError(dst, to.InitCheck(), destinationVolume);
    if (from.InitCheck() != B_OK || (destinationFD < 0 && to.InitCheck() != B_OK))
      throw std::runtime_error("Could not open copy metadata");
    status_t status;
    std::vector<char> buf(65536);
    std::vector<char> existing(verifyMerge ? buf.size() : 0);
    bool omitted = false;
    bool wroteAttribute = false;
    while ((status = from.GetNextAttrName(name)) == B_OK) {
      Check();
      if (fatFileMove && src == guardedSource) {
        if (copyInstead) continue;
        // The only attribute that legacy FAT exposes is filename-derived MIME.
        // Store the exact typed bytes to compare on the final name, not .tmp.
        if (!strcmp(name, "BEOS:TYPE")) {
          attr_info info{};
          auto rc = from.GetAttrInfo(name, &info);
          if (rc != B_OK) throw FilesystemError(src, rc);
          if (info.type == B_MIME_STRING_TYPE && info.size > 0 && info.size <= B_MIME_TYPE_LENGTH) {
            sourceMime.resize(info.size);
            const auto n = from.ReadAttr(name, info.type, 0, sourceMime.data(), info.size);
            if (n < 0) throw FilesystemError(src, n);
            if (n != info.size) throw std::runtime_error(src + ": incomplete source BEOS:TYPE read.");
            continue;
          }
        }
        OfferFatCopy(src, Outcome(src).destination, name);
        continue;
      }
      // FAT may synthesize BEOS:TYPE from a filename, even accepting a
      // write without storing the value. A Move cannot use Copy's waiver.
      if (recoverableMove && destinationVolume >= 0) {
        const auto &target = backingDevices.at(destinationVolume);
        if (target.fat && !target.attributes)
          throw std::runtime_error(src + ": FAT cannot store the source attribute " + name +
              ". Original retained. Use Copy to explicitly omit Haiku attributes.");
      }
      if (fatVolume >= 0) {
        if (!approvedFatVolumes.count(fatVolume)) {
          if (!h.confirmFatCopy)
            throw std::runtime_error(src + ": FAT cannot preserve Haiku attributes.");
          if (!h.confirmFatCopy(src, guardedJob->destination))
            throw Cancelled();
          CheckDestinationDevice(fatVolume);
          Guard();
          approvedFatVolumes.insert(fatVolume);
        }
        omitted = true;
        continue;
      }
      if (destinationAttributesUnavailable) {
        omitted = true;
        continue;
      }
      attr_info info;
      if (const auto rc = from.GetAttrInfo(name, &info); rc != B_OK) {
        CheckHardError(src, rc);
        throw std::runtime_error(src + ": attribute changed during copy");
      }
      if (verifyMerge) {
        attr_info target;
        const auto rc = to.GetAttrInfo(name, &target);
        CheckHardError(dst, rc, destinationVolume);
        if (rc != B_OK || target.type != info.type || target.size != info.size)
          throw std::runtime_error(dst + ": folder merge would lose source attribute " +
                                   name + "; source retained");
        if (info.size == 0)
          continue;
      } else if (info.size == 0 && restoreEmptyOnNewBfs) {
        const auto rc = RestoreNewEmptyAttribute(destinationFD, name, info.type);
        if (rc != B_OK)
          throw FilesystemError(dst, rc, destinationVolume,
              dst + ": cannot preserve empty attribute " + name);
        wroteAttribute = true;
        continue;
      } else if (info.size == 0 && !allowExtOmission) {
        throw std::runtime_error(
            src + ": zero-length attribute cannot be preserved: " + name);
      }
      off_t pos = 0;
      do {
        const ssize_t n = info.size == 0 ? 0 :
            from.ReadAttr(name, info.type, pos, buf.data(),
                          std::min<off_t>(buf.size(), info.size - pos));
        if (n < 0)
          CheckHardError(src, n);
        if (info.size != 0 && n <= 0)
          throw std::runtime_error(src + ": could not read attribute " + name);
        if (verifyMerge) {
          const auto read = to.ReadAttr(name, info.type, pos, existing.data(), n);
          if (read < 0)
            CheckHardError(dst, read, destinationVolume);
          if (read != n || memcmp(existing.data(), buf.data(), n) != 0)
            throw std::runtime_error(dst + ": folder merge would change attribute " +
                                     name + "; source retained");
        } else {
          // A zero-byte write does not reliably create an attribute on
          // Haiku; only try it to detect the EXT driver's lack of support.
          const ssize_t written = destinationFD >= 0
              ? fs_write_attr(destinationFD, name, info.type, pos, buf.data(), n)
              : to.WriteAttr(name, info.type, pos, buf.data(), n);
          const auto writeError = destinationFD >= 0 ? errno : written;
          // The Haiku EXT driver exposes read-only extended attributes on
          // writable volumes. Only accept its specific create-attribute error,
          // and only before any attribute data was written.
          if (written < 0 && writeError == EROFS && allowExtOmission && !wroteAttribute) {
            CopyNotice(src, "Haiku cannot write attributes on this EXT destination; source attributes were not copied.");
            return;
          }
          if (written < 0)
            CheckHardError(dst, writeError, destinationVolume);
          if (written != n)
            throw std::runtime_error(dst + ": could not preserve attribute " + name +
                                     (written < 0 ? ": " + std::string(strerror(writeError))
                                                  : ": short write"));
          if (n == 0)
            throw std::runtime_error(
                src + ": zero-length attribute cannot be preserved: " + name);
          wroteAttribute = true;
        }
        pos += n;
      } while (pos < info.size);
    }
    CheckHardError(src, status);
    if (status != B_ENTRY_NOT_FOUND)
      throw std::runtime_error(src + ": could not enumerate attributes");
    if (omitted)
      CopyNotice(src, fatVolume >= 0
          ? "Copied without Haiku attributes on FAT by request."
          : "Haiku cannot write attributes on this NTFS destination; source attributes were not copied.");
  }
  bool OrdinaryAttributes(const std::string &src, const std::string &dst,
                          int in, int out, dev_t sourceVolume, dev_t targetVolume) {
    const auto &source = backingDevices.at(sourceVolume);
    // Recent stock FAT has no attribute hooks; older FAT modules synthesize
    // attributes. Only an explicit unsupported reply on this inode proves absence.
    if (PlainCopy() && source.fat && !source.attributes &&
        AttributeDirectoryUnsupported(in, src)) {
      CopyNotice(src, "This FAT driver does not expose source attributes.");
      return true;
    }
    if (PlainCopy() && (source.readOnlyExfat || source.userland) && !source.attributes &&
        AttributeDirectoryUnsupported(in, src)) {
      CopyNotice(src, "Haiku does not expose attributes on this source; copied with the permissions reported by the driver.");
      return true;
    }
    if (NtfsAttributesUnavailable(in, sourceVolume, src)) {
      CopyNotice(src, "Haiku does not expose source attributes or Windows permissions on this NTFS driver; used destination creation permissions.");
      return false;
    }
    Attributes(src, dst, false, out, targetVolume, nullptr, ExtToBfsCopy(sourceVolume, targetVolume));
    return true;
  }
  static bool PrivateAccess(mode_t mode) {
    const mode_t publicAccess = S_ISDIR(mode) ? 0055 : 0044;
    return (mode & publicAccess) != publicAccess;
  }
  void RequireNtfsPermissions(const PinnedDirectory &parent, dev_t device,
                              const struct stat &source, const std::string &path) {
    if (!backingDevices.at(device).ntfs || (!deferCompletion && !PrivateAccess(source.st_mode)))
      return;
    // LNP1: the NTFS driver enforces the permissions it reports using DACLs.
    // Legacy drivers can report synthetic mode bits even for a broad Windows ACL.
    constexpr unsigned long kNtfsAclV1 = 0x4c4e5031;
    if (ioctl(parent.Descriptor(), kNtfsAclV1, nullptr, 0) == 0)
      return;
    if (errno != B_DEV_INVALID_IOCTL && errno != ENOTTY && errno != B_UNSUPPORTED &&
        errno != EINVAL)
      Fail(path, device, "cannot query NTFS permission support");
    throw std::runtime_error(path + ": NTFS driver cannot confirm on-disk permissions; source retained.");
  }
  void CheckCreationAccess(int fd, const struct stat &created, const struct stat &source,
                           const std::string &path, bool existing = false) {
    // A FUSE driver can synthesize mode bits, even after a successful chmod.
    // Do not populate a file or directory that exposes private source data.
    const auto &volume = backingDevices.at(created.st_dev);
    if (volume.ntfs && (deferCompletion || PrivateAccess(source.st_mode))) {
      // Only modify our new inode, never an existing merge directory. Match
      // principals before exposing content, even when mode bits already match.
      if (!SameOwner(created, source) &&
          (existing || fchown(fd, source.st_uid, source.st_gid)))
        throw std::runtime_error(path + ": NTFS cannot preserve source ownership; no data written here.");
      if (!existing) {
        // Test representability while the entry is empty; keep a private
        // staging mode until the normal finalization step opens permissions.
        const mode_t desired = source.st_mode & 07777;
        if ((created.st_mode & 07777) != desired && fchmod(fd, desired))
          Fail(path, created.st_dev, "NTFS cannot preserve source permissions");
        struct stat checked;
        if (fstat(fd, &checked) || !SameOwner(source, checked) ||
            (checked.st_mode & 07777) != desired)
          throw std::runtime_error(path + ": NTFS permission readback differs; no data written here.");
        const mode_t staging = desired & created.st_mode & 0777;
        if (staging != desired && fchmod(fd, staging))
          Fail(path, created.st_dev, "cannot restrict NTFS staging permissions");
        return;
      }
    }
    if (!(volume.userland || (volume.ntfs && (deferCompletion || PrivateAccess(source.st_mode)))) ||
        !(created.st_mode & ~source.st_mode & 0777))
      return;
    struct stat effective;
    if (existing || fchmod(fd, source.st_mode & 0777) || fstat(fd, &effective) ||
        (effective.st_mode & ~source.st_mode & 0777))
      throw std::runtime_error(path + ": destination cannot enforce the source access permissions; no data written here.");
  }
  bool SetCopyMode(int fd, mode_t mode, dev_t volume, const std::string &path) {
    if (!fchmod(fd, mode & 07777))
      return true;
    if (errno == B_UNSUPPORTED && NtfsCopy(volume) && !PrivateAccess(mode))
      return false;
    Fail(path);
    return false;
  }
  void PermissionNotice(const std::string &src) {
    CopyNotice(src, kNtfsPermissionNotice);
  }
  void DurabilityNotice(const std::string &src) {
    CopyNotice(src, kNtfsDurabilityNotice);
  }
  std::string SeparateName(const std::string &dst, bool directory) {
    const auto leaf = Leaf(dst);
    const auto dot = leaf.find_last_of('.');
    const auto split = directory || dot == 0 || dot == std::string::npos ? leaf.size() : dot;
    const auto parent = ParentLocation(dst);
    const auto reported = pathconf(parent.c_str(), _PC_NAME_MAX);
    const size_t limit = reported > 0 ? std::min<long>(reported, B_FILE_NAME_LENGTH - 1)
                                      : B_FILE_NAME_LENGTH - 1;
    const auto extension = leaf.substr(split);
    for (uint64_t number = 2;; ++number) {
      Check();
      const auto suffix = " (" + std::to_string(number) + ")";
      if (suffix.size() > limit)
        return {};
      const auto name = suffix.size() + extension.size() < limit
          ? SuffixedLeafName(leaf.substr(0, split), suffix + extension, limit)
          : SuffixedLeafName(leaf, suffix, limit);
      const auto proposed = Join(parent, name);
      struct stat node;
      if (lstat(proposed.c_str(), &node))
        return errno == ENOENT ? proposed : "";
    }
  }
  Decision AskCopy(const std::string &src, const std::string &dst, std::string &proposed,
                   const struct stat &source, const struct stat &existing, KeptMatch *kept,
                   bool offerBackup = false) {
    CopyConflict question{src, dst, proposed, source.st_size, existing.st_size,
                          source.st_mtime, existing.st_mtime, true, {}, {}};
    question.offerBackup = offerBackup;
    bool applied = false;
    if (guardedJob->action == Action::Copy && !previewRoots.empty()) {
      question.preview = [&](const std::function<bool()> &proceed, CopyRulePreview &preview) {
        auto pending = [&](const std::string &path) -> EntryOutcome {
          if (pendingOutcome && pendingOutcome->source == path) return *pendingOutcome;
          if (h.report) {
            auto row = h.report->FindOutcome(path);
            if (h.report->Incomplete()) throw std::runtime_error("Job history is incomplete.");
            return row;
          }
          const auto it = outcomeIndex.find(path);
          return it == outcomeIndex.end() ? EntryOutcome{path, "", "unprocessed", ""} : result.outcomes[it->second];
        };
        auto merge = [&](const std::string &from, const std::string &to, const struct stat &node) {
          const auto it = directoryClaims.find(Key(node));
          if (it != directoryClaims.end() && it->second != from) return false;
          auto parent = PinParent(ParentLocation(to), {});
          return parent.HasExactLeaf(Leaf(to));
        };
        CopyRuleMatches offered;
        InspectCopyConflicts(*guardedJob, guardedSource, question, {source, existing},
                             previewRoots, pending, merge, proceed, preview, &offered);
        preview.Offer(std::move(offered));
      };
      question.applyPreview = [&](CopyRulePreview &preview) {
        approvedMatches = preview.TakeMatches();
        applied = !approvedMatches.empty();
      };
    }
    for (;;) {
      const auto it = approvedMatches.find(src);
      if (it != approvedMatches.end()) {
        auto match = std::move(it->second);
        approvedMatches.erase(it);
        if (dst == match.destination && StillMatchesCopyRule(src, match, [&] { Check(); return true; })) {
          if (!match.keepBoth) {
            Outcome(src, dst).detail = LabelsFor(match.rule).detail;
            return Decision::Skip;
          }
          if (kept) {
            // The ordinary suggestion may have been occupied while the preview was open.
            auto available = SeparateName(dst, false);
            if (!available.empty()) {
              proposed = std::move(available);
              kept->emplace(std::move(match));
              return Decision::KeepBoth;
            }
          }
        }
      }
      const auto decision = h.copyConflict(question);
      if (decision != Decision::ApplyPreview) return decision;
      // An affirmative preview is a snapshot for this runner, not Skip All.
      // A nonmatching active pair must still ask its ordinary conflict question.
      if (!applied) return Decision::Abort;
      applied = false;
    }
  }
  bool ChooseSeparate(const std::string &src, std::string &dst, const struct stat &source,
                      const struct stat &existing, const std::string &reason, KeptMatch *kept = nullptr) {
    if (skipAll) {
      ++result.skipped;
      return false;
    }
    auto proposed = SeparateName(dst, S_ISDIR(source.st_mode));
    if (h.copyConflict && !h.privateStaging && !guardedJob->copyForArchiveMove &&
        !proposed.empty()) {
      const auto decision = AskCopy(src, dst, proposed, source, existing, kept);
      if (decision == Decision::Abort)
        throw Cancelled();
      if (decision == Decision::Skip || decision == Decision::SkipAll) {
        skipAll = decision == Decision::SkipAll;
        ++result.skipped;
        return false;
      }
      if (decision == Decision::KeepBoth) {
        Guard();
        dst = proposed;
        Outcome(src, dst);
        return true;
      }
    }
    throw std::runtime_error(reason + "; not replaced or merged. Choose a separate name.");
  }
  bool Allow(std::string &dst, const std::string &src, const struct stat &incoming,
             const struct stat &existing, bool &keepBoth, KeptMatch &kept,
             bool offerBackup, bool &backupReplace) {
    if (guardedJob && guardedJob->action == Action::Duplicate)
      throw std::runtime_error(
          dst + ": already exists; duplicate does not overwrite");
    Decision d;
    if (replaceStagedMembers)
      d = Decision::Replace;
    else if (h.copyConflict && !h.privateStaging && !guardedJob->copyForArchiveMove &&
        S_ISREG(incoming.st_mode) &&
        S_ISREG(existing.st_mode)) {
      auto proposed = SeparateName(dst, false);
      if (proposed.empty())
        d = h.conflict ? h.conflict(dst) : Decision::Abort;
      else
        d = AskCopy(src, dst, proposed, incoming, existing, &kept, offerBackup);
      if (d == Decision::BackupReplace && offerBackup) {
        Guard();
        backupReplace = true;
        return true;
      }
      if (d == Decision::KeepBoth) {
        if (proposed.empty())
          throw std::runtime_error(dst + ": no suitable new name");
        dst = proposed;
        keepBoth = true;
      }
    } else {
      d = h.conflict ? h.conflict(dst) : Decision::Abort;
      if (d == Decision::KeepBoth)
        throw std::runtime_error("Keep both is unavailable for this conflict");
    }
    if (d == Decision::Abort)
      throw Cancelled();
    if (d == Decision::SkipAll)
      skipAll = true;
    if (d == Decision::Skip || d == Decision::SkipAll) {
      result.skipped++;
      return false;
    }
    Guard();
    // renameat() can overwrite a different inode installed after confirmation.
    // Capturing the old entry first would expose a missing or partial target.
    if (h.privateStaging && h.discardStagedMember && S_ISREG(incoming.st_mode) &&
        (d == Decision::Replace || d == Decision::ReplaceAll)) {
      h.discardStagedMember(dst, existing);
      replaceStagedMembers |= d == Decision::ReplaceAll;
      return true;
    }
    if (!keepBoth)
      throw std::runtime_error(dst + ": Haiku cannot safely replace the selected file. "
                                     "The existing entry was left untouched; choose a separate name.");
    return true;
  }
  using Snapshot = std::map<std::string, struct stat>;
  void SnapshotTree(const std::string &path, Snapshot &entries, dev_t volume,
                    unsigned depth = 0) {
    Check();
    if (depth > 64 || entries.size() >= 200000)
      throw std::runtime_error("Folder tree exceeds the safe operation limit");
    struct stat st;
    if (lstat(path.c_str(), &st))
      Fail(path);
    if (st.st_dev != volume)
      throw std::runtime_error(path +
                               ": refusing to traverse another mounted volume");
    // Copy-and-cleanup cannot preserve links to the original inode. The
    // same-volume rename path does not need a snapshot and preserves links.
    if (guardedJob->action == Action::Move && !S_ISDIR(st.st_mode) && st.st_nlink > 1)
      throw std::runtime_error(path +
                               ": use Copy for hard-linked entries; source retained");
    entries.emplace(path, st);
    if (!S_ISDIR(st.st_mode))
      return;
    Dir dir(opendir(path.c_str()), closedir);
    if (!dir)
      Fail(path);
    while (auto e = NextEntry(dir.get(), path)) {
      if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, ".."))
        continue;
      SnapshotTree(Join(path, e->d_name), entries, volume, depth + 1);
    }
  }
  // Find existing nested directory conflicts before any sibling is delivered.
  // CopyEntry checks again through pinned parents before using each merge.
  void CheckMoveMerges(const std::string &source, const std::string &destination,
                       const Snapshot &tree) {
    std::set<std::string> separate;
    for (const auto &[path, selected] : tree) {
      if (!S_ISDIR(selected.st_mode))
        continue;
      Check();
      if (separate.count(ParentLocation(path))) {
        separate.insert(path);
        continue;
      }
      const auto target = destination + path.substr(source.size());
      struct stat existing;
      if (!Exists(target, &existing))
        continue;
      if (!S_ISDIR(existing.st_mode))
        throw std::runtime_error(target + ": destination is not a directory; not replaced");
      RequireSameMoveVolume(guardedJob->expectedDestination.device, existing.st_dev);
      auto parent = PinParent(ParentLocation(target));
      if (!DirectoryConflict(existing, path, target, parent).empty()) {
        separate.insert(path);
        continue;
      }
      try {
        VerifyMoveMetadata(selected, existing, target);
      } catch (const std::runtime_error &error) {
        Outcome(path, target);
        Problem(path, error.what());
        throw;
      }
    }
  }
  bool SameEntryData(const struct stat &a, const struct stat &b) {
    return a.st_dev == b.st_dev && a.st_ino == b.st_ino &&
           a.st_mode == b.st_mode && SameOwner(a, b) && a.st_size == b.st_size &&
           a.st_mtim.tv_sec == b.st_mtim.tv_sec &&
           a.st_mtim.tv_nsec == b.st_mtim.tv_nsec;
  }
  bool SameEntry(const struct stat &a, const struct stat &b) {
    return SameEntryData(a, b) && a.st_ctim.tv_sec == b.st_ctim.tv_sec &&
           a.st_ctim.tv_nsec == b.st_ctim.tv_nsec;
  }
  void VerifyCopy(const std::string &source, const struct stat &original) {
    if (!deferCompletion)
      return;
    const auto recorded = copied.find(source);
    if (recorded == copied.end())
      throw std::runtime_error(source + ": no committed copy; source retained");
    const auto &copy = recorded->second;
    CheckDestinationDevice(copy.committed.st_dev);
    if (!recoverableMove)
      RequireSameMoveVolume(original.st_dev, copy.committed.st_dev);
    struct stat now;
    if (lstat(copy.destination.c_str(), &now) || !SameEntry(copy.committed, now)) {
      auto &row = Outcome(source);
      row.status = "failed";
      row.detail = copy.destination + ": destination changed; source retained";
      const std::string error = row.detail;
      if (source != guardedSource)
        Outcome(guardedSource).status = "partial";
      throw std::runtime_error(error);
    }
    if (fatFileMove && (copyInstead || !sourceMime.empty())) {
      FD input(open(source.c_str(), O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC));
      if (input.n < 0) Fail(source, original.st_dev);
      FD target(open(copy.destination.c_str(), O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC));
      if (target.n < 0) Fail(copy.destination, now.st_dev);
      struct stat pinned;
      if (fstat(input.n, &pinned) || !SameEntry(pinned, original))
        throw std::runtime_error(source + ": source changed before verification.");
      if (fstat(target.n, &pinned) || !SameEntry(pinned, now))
        throw std::runtime_error(copy.destination + ": destination changed before verification.");
      auto checkpoint = [&](size_t) {
        Check();
        CheckSourceDevice(original.st_dev);
        CheckDestinationDevice(now.st_dev);
      };
      try {
        VerifyDeliveredBytes(std::exchange(input.n, -1), std::exchange(target.n, -1),
                             original.st_size, checkpoint);
      } catch (const RemovableCopyInterrupted &error) {
        if (!error.folder.empty()) throw;
        const auto &scope = backingDevices.at(now.st_dev);
        if (!scope.watchable || error.endpoint == TransferEndpoint::Source)
          throw std::runtime_error(error.what());
        throw RemovableCopyInterrupted(error.what(), scope.mount.empty() ? ParentLocation(copy.destination) : scope.mount);
      }
      target.n = open(copy.destination.c_str(), O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
      if (target.n < 0) Fail(copy.destination, now.st_dev);
      if (fstat(target.n, &pinned) || !SameEntry(pinned, now) ||
          (!copyInstead && !FinalMimeMatches(target.n, copy.destination, now.st_dev)))
        throw std::runtime_error(copy.destination + ": final file or MIME changed; original retained.");
      if (lstat(source.c_str(), &pinned) || !SameEntry(pinned, original))
        throw std::runtime_error(source + ": source changed during verification.");
    }
    VerifyMoveMetadata(original, now, copy.destination);
  }
  void VerifyCopiedTree(const std::string &root, const Snapshot &before) {
    Snapshot after;
    SnapshotTree(root, after, before.at(root).st_dev);
    if (before.size() != after.size())
      throw std::runtime_error(
          root + ": source changed; copied data kept and source retained");
    for (auto &entry : before) {
      auto found = after.find(entry.first);
      VerifyCopy(entry.first, entry.second);
      if (found == after.end() || !SameEntry(entry.second, found->second))
        throw std::runtime_error(
            root + ": source changed; copied data kept and source retained");
    }
  }
  void RetainMovedSource(const std::string &source, const Snapshot &before) {
    const auto volume = before.at(source).st_dev;
    CheckSourceDevice(volume);
    CheckDestinationDevice(guardedJob->expectedDestination.device);
    Check();
    VerifyCopiedTree(source, before);
    Guard();
    CheckSourceDevice(volume);
    CheckDestinationDevice(guardedJob->expectedDestination.device);
    // A cached read/flush is not proof of durable destination data. Only
    // rename the intact original into its own volume's recoverable Trash.
    bool locationUnconfirmed = false;
    std::string trash;
    try {
      trash = MoveToTrash(source, &guardedJob->expectedSources.at(source), &locationUnconfirmed);
    } catch (...) {
      if (locationUnconfirmed && RecordingMove()) {
        for (const auto &entry : copied)
          Outcome(entry.first).status = "copied; source location not confirmed";
      }
      throw;
    }
    for (const auto &entry : copied)
      Outcome(entry.first).status = "moved";
    Outcome(source).detail = "Original kept in Trash: " + trash;
    ++result.recoverableMoves;
  }
  void RemoveCopied(const std::string &root, const Snapshot &before,
                    bool *removedAny = nullptr) {
    VerifyCopiedTree(root, before);
    struct SelectedLinks {
      std::vector<std::string> names;
      struct stat revision;
    };
    std::map<NodeKey, SelectedLinks> links;
    if (guardedJob->action == Action::Delete) {
      for (const auto &[path, selected] : before) {
        if (!S_ISDIR(selected.st_mode) && selected.st_nlink > 1) {
          auto &group = links[Key(selected)];
          group.names.push_back(path);
          group.revision = selected;
        }
      }
    }
    // Reverse path order visits children before parents. Never enumerate new
    // entries during deletion: rmdir fails safely if a new child appears after
    // the snapshot.
    for (auto it = before.rbegin(); it != before.rend(); ++it) {
      Check();
      Guard();
      const auto parentPath = ParentLocation(it->first);
      const auto leaf = Leaf(it->first);
      FD parent(open(parentPath.c_str(), O_RDONLY | O_DIRECTORY));
      struct stat now, parentNode;
      if (parent.n < 0 || fstat(parent.n, &parentNode) ||
          fstatat(parent.n, leaf.c_str(), &now, AT_SYMLINK_NOFOLLOW))
        Fail(it->first);
      const auto expectedParent = before.find(parentPath);
      if (expectedParent != before.end() &&
          (parentNode.st_dev != expectedParent->second.st_dev ||
           parentNode.st_ino != expectedParent->second.st_ino))
        throw std::runtime_error(parentPath + ": source folder changed during cleanup");
      VerifyCopy(it->first, it->second);
      bool directory = S_ISDIR(it->second.st_mode);
      VerifyMoveMetadata(it->second, now, it->first);
      auto group = links.find(Key(it->second));
      const auto &revision = group == links.end() ? it->second : group->second.revision;
      if (now.st_ino != revision.st_ino || now.st_dev != revision.st_dev ||
          (!directory && (!SameEntry(revision, now) || revision.st_nlink != now.st_nlink))) {
        const std::string error = it->first + ": source changed during cleanup; left untouched";
        Problem(it->first, error);
        throw std::runtime_error(error);
      }
      // Never widen access to a held source. A regular, already public FAT
      // file cannot be written by other users, and the holder is in exactly
      // the same parent. Private files and all deletion routes stay private.
      const bool publicFatMove = guardedJob->action == Action::Move && !recoverableMove &&
          it->first == guardedSource && S_ISREG(now.st_mode) && now.st_uid == geteuid() &&
          (now.st_mode & 0066) == 0044 && backingDevices.at(now.st_dev).fat;
      HeldEntry captured(parent.n, parentPath, leaf, {}, publicFatMove
          ? HeldEntry::Access::PublicReadOnlyFatFile : HeldEntry::Access::Private);
      bool uncertainCapture = false;
      try {
        captured.Take(now, &uncertainCapture);
        VerifyCopy(it->first, it->second);
        captured.Discard();
      } catch (const std::runtime_error &error) {
        if (captured.HasEntry()) {
          if (removedAny)
            *removedAny = true;
          Outcome(it->first).status = "failed";
          AddError("Inspect captured source in " + captured.Location());
        }
        if (RecordingMove() && (captured.HasEntry() || uncertainCapture)) {
          Outcome(it->first).status = "copied; source location not confirmed";
          if (it->first != root) Outcome(root).status = "partial";
        }
        Problem(it->first, error.what());
        throw;
      }
      Removed(it->first);
      if (removedAny)
        *removedAny = true;
      if (group != links.end()) {
        auto &remaining = group->second;
        remaining.names.pop_back();
        if (!remaining.names.empty()) {
          // unlink changed this inode's ctime and link count. Observe the
          // resulting revision immediately, before callbacks or the next item.
          // Every later removal must still match that full revision.
          const auto &next = remaining.names.back();
          struct stat after;
          if (lstat(next.c_str(), &after) || !SameEntryData(now, after) ||
              after.st_nlink != now.st_nlink - 1) {
            const std::string error = next + ": linked source changed during cleanup; left untouched";
            Problem(next, error);
            throw std::runtime_error(error);
          }
          remaining.revision = after;
        }
      }
      // The removal has committed. Poll before the next entry, not after
      // this one: a late cancellation cannot bring the source back.
      if (h.progress)
        h.progress(it->first, 0);
    }
  }
  void CopyBytes(int input, int output, const std::string &src,
                 const std::string &dst, bool reportProgress, dev_t inputDevice, dev_t outputDevice,
                 Sha256 *digest = nullptr, const std::function<void(size_t)> &afterWrite = {},
                 const std::function<void()> &beforeFirstWrite = {}) {
    std::vector<char> buffer(131072);
    bool firstWrite = true;
    for (;;) {
      Check();
      const auto count = read(input, buffer.data(), buffer.size());
      if (!count)
        return;
      if (count < 0) {
        if (errno == EINTR)
          continue;
        Fail(src, inputDevice);
      }
      if (firstWrite && beforeFirstWrite) beforeFirstWrite();
      firstWrite = false;
      for (ssize_t offset = 0; offset < count;) {
        const auto written = WriteStaging(output, buffer.data() + offset, count - offset);
        if (written < 0 && errno == EINTR)
          continue;
        if (written <= 0)
          throw FilesystemError(dst, written == 0 ? EIO : errno, outputDevice);
        offset += written;
      }
      if (digest) digest->Update(buffer.data(), count);
      if (afterWrite) afterWrite(count);
      if (reportProgress)
        Tick(src, count);
    }
  }
  void SyncCopiedFile(int fd, const struct stat &source,
                      const std::string &path, bool ntfs) {
    const struct timespec times[2] = {source.st_atim, source.st_mtim};
    // NTFS updates mtime when flushed file pages reach the driver.
    if ((ntfs && fsync(fd)) || futimens(fd, times) || fsync(fd))
      Fail(path);
  }
  void CommitUnusedName(const std::string &source, const std::string &dst,
                        const struct stat &selected, const PinnedDirectory &parent,
                        bool renameInPlace = false, const std::string *moveInput = nullptr) {
    Guard();
    parent.Verify();
    if (Exists(dst))
      throw std::runtime_error(dst + ": already exists; not replaced");
    BDirectory directory(ParentLocation(dst).c_str());
    struct stat opened, pinned;
    if (directory.GetStat(&opened) != B_OK || fstat(parent.Descriptor(), &pinned) ||
        opened.st_dev != pinned.st_dev || opened.st_ino != pinned.st_ino)
      throw std::runtime_error(dst + ": destination folder changed; left untouched");
    BEntry entry;
    if (renameInPlace)
      entry.SetTo(&directory, Leaf(source).c_str(), false);
    else
      entry.SetTo(source.c_str(), false);
    if (entry.GetStat(&opened) != B_OK || opened.st_dev != selected.st_dev ||
        opened.st_ino != selected.st_ino)
      throw std::runtime_error(source + ": entry changed; left untouched");
    // Haiku's native no-replace option is not atomic against concurrent writers.
    const auto leaf = Leaf(dst);
    const status_t status = renameInPlace ? entry.Rename(leaf.c_str(), false)
                                          : entry.MoveTo(&directory, leaf.c_str(), false);
    if (renameInPlace && status == B_FILE_EXISTS)
      throw std::runtime_error(dst + ": already exists; not replaced");
    if (status != B_OK) {
      if (moveInput && status != B_FILE_EXISTS)
        NoteUncertainMoveMutation(*moveInput, dst, status);
      throw FilesystemError(dst, status, selected.st_dev);
    }
  }
  struct stat PublishNewFile(const std::string &src, const std::string &dst,
                             const std::string &tmp, PinnedDirectory &parentDirectory,
                             FD &input, BNode &metadata, const struct stat &staged,
                             bool &published, bool ntfsPlainCopy, dev_t sourceVolume, const KeptMatch &kept,
                             const std::string &expectedDigest) {
    const int parent = parentDirectory.Descriptor();
    const auto leaf = Leaf(tmp);
    // BFS does not support hard links, and BEntry::MoveTo(false) checks
    // existence separately from rename. Claim the new leaf exclusively
    // and never reopen it by name for writing. Keep the verified stage
    // and publishing journal until the new inode has been flushed.
    struct stat opened;
    if (input.n >= 0 && fstat(input.n, &opened))
      Fail(tmp, staged.st_dev);
    if (input.n < 0 || !SameEntry(opened, staged))
      throw std::runtime_error(tmp + ": staging changed before publication");
    if (!StagingSpaceAvailable(parent, staged.st_size))
      Fail(dst);
    parentDirectory.Verify();
    GuardSourceDirectories();
    if (kept) {
      const auto proceed = [&] { Check(); return true; };
      if (!CopyRuleStageMatches(input.n, *kept, proceed) || !StillMatchesCopyRule(src, *kept, proceed))
        throw StaleKeepBoth();
      parentDirectory.Verify();
    }
    if (comparedFile || !guardedJob->expectedArchiveSets.empty()) Guard();
    FD final(openat(parent, Leaf(dst).c_str(), O_RDWR | O_CREAT | O_EXCL |
                    O_NOFOLLOW | O_CLOEXEC, 0600));
    if (final.n < 0) {
      const int error = errno;
      if (error == EEXIST) {
        if (kept) throw StaleKeepBoth();
        throw std::runtime_error(dst + ": new destination already exists; no file was replaced");
      }
      NoteUncertainMoveMutation(src, dst, error);
      throw FilesystemError(dst, error);
    }
    // O_EXCL created a visible name. Record the mutation before even
    // asking for its identity: that first fstat can fail, too.
    published = true;
    ++mutations;
    Outcome(src, dst).status = "partial";
    const auto stagingDetail = Outcome(src).detail;
    Outcome(src).detail = "Publication incomplete; inspect the new file and recovery stage.";
    struct stat reserved;
    if (fstat(final.n, &reserved))
      Fail(dst, staged.st_dev);
    publishedFiles.emplace(Key(reserved), src);
    CheckCreationAccess(final.n, reserved, staged, dst);
    const auto &backing = backingDevices.at(staged.st_dev);
    struct stat publicationMetadata = staged;
    bool extPrecisionLost = false;
    if (PlainCopy() && backing.writableExt && staged.st_mtim.tv_nsec != 0) {
      // Haiku EXT can store fractions on one inode but not another on the
      // same volume. Probe our empty inode before there's any payload to
      // confuse a later change with a limitation of this particular inode.
      const struct timespec times[] = {staged.st_atim, staged.st_mtim};
      struct stat probe;
      if (futimens(final.n, times) || fstat(final.n, &probe))
        Fail(dst, staged.st_dev);
      if (Key(probe) != Key(reserved) || !SameOwner(probe, reserved) ||
          probe.st_mode != reserved.st_mode || probe.st_size != 0 ||
          probe.st_mtim.tv_sec != staged.st_mtim.tv_sec ||
          (probe.st_mtim.tv_nsec != staged.st_mtim.tv_nsec && probe.st_mtim.tv_nsec != 0))
        throw std::runtime_error(dst + ": could not confirm EXT timestamp precision");
      extPrecisionLost = probe.st_mtim.tv_nsec == 0;
      publicationMetadata.st_mtim = probe.st_mtim;
    }
    FD verify(dup(final.n));
    if (verify.n < 0)
      Fail(dst);
    SetMoveOwner(final.n, staged, dst);
    if (metadata.InitCheck() == B_OK)
      Attributes(tmp, dst, false, final.n, staged.st_dev, &metadata,
                 ExtToBfsCopy(sourceVolume, staged.st_dev));
    Sha256 hash;
    const bool captureReceipt = h.captureReceipt && !h.privateStaging;
    Sha256 *receipt = captureReceipt || !expectedDigest.empty() ? &hash : nullptr;
    if (backing.removable) {
      const auto permissions = ntfsPlainCopy && !PrivateAccess(staged.st_mode) ? StagingPermissions::PreserveIfSupported
                                          : StagingPermissions::Preserve;
      FD workerInput((extPrecisionLost || newFileDigest) ? dup(input.n) : std::exchange(input.n, -1));
      if (workerInput.n < 0)
        Fail(tmp, staged.st_dev);
      try {
        WriteRemovableStagingFile(std::exchange(workerInput.n, -1),
                                  std::exchange(final.n, -1), publicationMetadata,
                                  [&](size_t) {
                                    Check();
                                    CheckDestinationDevice(staged.st_dev);
                                  }, true, permissions, backing.ntfs, receipt);
      } catch (const RemovableCopyInterrupted &) {
        throw RemovableCopyInterrupted(dst + ": publication interrupted; "
            "inspect the incomplete file. " + UnconfirmedStage(tmp),
            backing.mount.empty() ? ParentLocation(dst) : backing.mount);
      }
    } else {
      CopyBytes(input.n, final.n, tmp, dst, false, staged.st_dev, staged.st_dev, receipt);
      GuardSourceDirectories();
      SetCopyMode(final.n, staged.st_mode, staged.st_dev, dst);
      SyncCopiedFile(final.n, publicationMetadata, dst, backing.ntfs);
      if (close(std::exchange(final.n, -1)))
        Fail(dst);
    }
    const auto deliveredDigest = receipt ? hash.Finish() : std::string();
    if (!expectedDigest.empty() && deliveredDigest != expectedDigest)
      throw std::runtime_error(dst + ((replacement || newFileDigest) ? ": publication bytes differ from the confirmed comparison"
                                                  : ": publication bytes do not match the verified resumed copy"));
    mode_t expectedMode = staged.st_mode;
    if (backing.fat && (PlainCopy() || recoverableMove)) {
      // FAT derives execute bits from the filename, not from fchmod. Use
      // those observed on the exclusively created final file, not its .tmp stage.
      constexpr mode_t execute = S_IXUSR | S_IXGRP | S_IXOTH;
      expectedMode = (expectedMode & ~execute) | (reserved.st_mode & execute);
    }
    struct stat finalStat;
    if (fstat(verify.n, &finalStat) ||
        fstatat(parent, Leaf(dst).c_str(), &opened, AT_SYMLINK_NOFOLLOW))
      Fail(dst, staged.st_dev);
    if (Key(finalStat) != Key(reserved) || finalStat.st_size != staged.st_size ||
        finalStat.st_mode != expectedMode ||
        finalStat.st_mtim.tv_sec != publicationMetadata.st_mtim.tv_sec ||
        finalStat.st_mtim.tv_nsec != publicationMetadata.st_mtim.tv_nsec ||
        (extPrecisionLost && !SameOwner(finalStat, reserved)) ||
        !SameEntry(opened, finalStat))
      throw std::runtime_error(dst + ": published file changed");
    VerifyMoveMetadata(staged, finalStat, dst);
    if (fstatat(parent, leaf.c_str(), &opened, AT_SYMLINK_NOFOLLOW))
      Fail(tmp, staged.st_dev);
    if (!SameEntry(opened, staged))
      throw std::runtime_error(tmp + ": staging changed during publication");
    try {
      FlushDestination(parentDirectory, staged.st_dev, false, ntfsPlainCopy);
    } catch (...) {
      auto &row = Outcome(src, dst);
      row.status = "published-flush-failed";
      row.detail = "File published, but its directory durability could not be confirmed. " +
                   UnconfirmedStage(tmp);
      try { throw; }
      catch (const RemovableCopyInterrupted &error) {
        throw RemovableCopyInterrupted(row.detail + ". " + error.what(), error.folder);
      } catch (const FilesystemError &error) {
        CheckRemovableFailure(error);
        throw std::runtime_error(row.detail + ". " + error.what());
      } catch (const std::runtime_error &error) {
        throw std::runtime_error(row.detail + ". " + error.what());
      } catch (const Cancelled &) {
        AddError(row.detail);
        throw;
      }
    }
    if (extPrecisionLost || partialCopy || replacement || newFileDigest) {
      FD stageRead(dup(input.n)), finalRead(dup(verify.n));
      if (stageRead.n < 0 || finalRead.n < 0)
        Fail(dst, staged.st_dev);
      try {
        VerifyDeliveredBytes(std::exchange(stageRead.n, -1), std::exchange(finalRead.n, -1),
                             staged.st_size, [&](size_t) {
                               Check();
                               CheckDestinationDevice(staged.st_dev);
                             });
      } catch (const RemovableCopyInterrupted &error) {
        if (!backing.watchable)
          throw std::runtime_error(error.what());
        throw RemovableCopyInterrupted(error.what(),
            backing.mount.empty() ? ParentLocation(dst) : backing.mount);
      }
      struct stat current, named, stageNow, stageNamed;
      if (fstat(verify.n, &current) ||
          fstatat(parent, Leaf(dst).c_str(), &named, AT_SYMLINK_NOFOLLOW))
        Fail(dst, staged.st_dev);
      if (!SameEntry(finalStat, current) || !SameEntry(finalStat, named))
        throw std::runtime_error(dst + ": published file changed during readback");
      if (fstat(input.n, &stageNow) ||
          fstatat(parent, leaf.c_str(), &stageNamed, AT_SYMLINK_NOFOLLOW))
        Fail(tmp, staged.st_dev);
      if (!SameEntry(staged, stageNow) || !SameEntry(staged, stageNamed))
        throw std::runtime_error(tmp + ": staging changed during readback");
    }
    // Some userspace drivers cannot retire an unlinked inode safely while
    // descriptors still reference it. Finish all stage reads before unlink.
    if (backing.userland) {
      metadata.Unset();
      if (input.n >= 0 && close(std::exchange(input.n, -1)))
        Fail(tmp);
    }
    Outcome(src).detail = stagingDetail;
    if (unlinkat(parent, leaf.c_str(), 0)) {
      const int error = errno;
      ++mutations;
      Outcome(src, dst).status = "published-recovery-pending";
      UnconfirmedStage(tmp);
      throw FilesystemError(tmp, error);
    }
    if (extPrecisionLost)
      CopyNotice(src, "Haiku EXT stored the modification time with whole-second precision.");
    if (captureReceipt) {
      auto &row = Outcome(src, dst);
      row.deliveredSha256 = deliveredDigest;
      row.deliveredRevision = FileRevisionKey(finalStat);
    }
    return finalStat;
  }
  bool Copy(const std::string &src, std::string &dst,
            unsigned depth = 0) {
    Outcome(src, dst);
    const size_t before = mutations, uncertainBefore = uncertainMoveMutations;
    struct stat retrySource{};
    const auto requested = dst;
    bool folder = false;
    auto recordPartial = [&] {
      if (before == mutations) {
        if (uncertainBefore == uncertainMoveMutations) return false;
        if (Outcome(src).status == "unprocessed") Outcome(src).status = "not confirmed";
        return true;
      }
      if (folder && !depth && !deferCompletion)
        ++result.partialCopies;
      if (Outcome(src).status == "unprocessed")
        Outcome(src).status = "partial";
      return true;
    };
    try {
      bool complete, retryConflict = false;
      for (;;) {
        KeptMatch kept;
        try {
          complete = CopyEntry(src, dst, depth, folder, kept, retryConflict, retrySource);
          break;
        } catch (const StaleKeepBoth &) {
          // No destination was published. Never reinterpret vanished files
          // as consent to create a new file at the original conflicting name.
          dst = kept->destination;
          Outcome(src, dst);
          retryConflict = true;
        }
      }
      if (!complete && !recordPartial())
        Outcome(src).status = "skipped";
      return complete;
    } catch (const Cancelled &) {
      recordPartial();
      auto &row = Outcome(src);
      if (row.status == "unprocessed") {
        if (RecordingMove()) row.status = "cancelled";
        row.detail = "Cancelled before commit.";
      }
      throw;
    } catch (const std::runtime_error &error) {
      recordPartial();
      Problem(src, error.what());
      if (h.report && S_ISREG(retrySource.st_mode) && requested == dst &&
          Outcome(src).status == "failed" && before == mutations) {
        NodeIdentity parent = guardedJob->expectedDestination;
        if (depth && !copyDirectories.empty()) {
          const auto &dir = copyDirectories.back().target;
          parent = {int32_t(dir.st_dev), int64_t(dir.st_ino)};
        }
        h.report->RecordRetry(src, dst, retrySource, parent);
      }
      throw;
    }
  }
  void VerifyComparedBytes(const std::string &path, const struct stat &revision,
                           const std::string &expected) {
    Sha256 digest;
    ReadLocalFile(path, revision,
        [&](const char *bytes, size_t n) { digest.Update(bytes, n); }, {h.proceed});
    if (digest.Finish() != expected)
      throw std::runtime_error(path + ": file contents differ from the comparison. Update stopped.");
  }
  bool CopyEntry(const std::string &src, std::string &dst, unsigned depth,
                 bool &folder, KeptMatch &kept, bool retryConflict, struct stat &retrySource) {
    Check();
    if (depth > 64)
      throw std::runtime_error("Folder tree exceeds the safe copy depth");
    Guard();
    struct stat st;
    if (lstat(src.c_str(), &st) != 0)
      Fail(src);
    if (comparedFile && (!S_ISREG(st.st_mode) || !SameEntry(*comparedFile, st)))
      throw std::runtime_error(src + ": source changed since comparison");
    if (h.report && PlainCopy() && S_ISREG(st.st_mode))
      retrySource = st;
    folder = S_ISDIR(st.st_mode);
    if (h.fileSize && S_ISREG(st.st_mode))
      h.fileSize(src, st.st_size);
    struct stat before {};
    bool existed = Exists(dst, &before);
    if (replacement) {
      if (!existed || !SameLocalRevision(before, replacement->target))
        throw std::runtime_error(dst + ": destination changed since comparison; not replaced.");
      VerifyComparedBytes(src, st, replacement->sourceDigest);
      VerifyComparedBytes(dst, before, replacement->targetDigest);
    } else if (comparedFile && existed)
      throw std::runtime_error(dst + ": destination now exists; not replaced");
    CheckSourceDevice(st.st_dev);
    if (existed && (deferCompletion || guardedJob->copyForArchiveMove))
      RequireSameMoveVolume(guardedJob->expectedDestination.device, before.st_dev);
    if (existed && guardedJob && guardedJob->action == Action::Duplicate)
      throw std::runtime_error(
          dst + ": already exists; duplicate does not overwrite");
    if (existed && st.st_dev == before.st_dev && st.st_ino == before.st_ino)
      throw std::runtime_error(src +
                               ": source and destination are the same entry");
    if (existed && h.checkOverwrite)
      h.checkOverwrite(dst, before);
    if (existed && selectedTransferRoots.count(Key(before)))
      throw std::runtime_error(dst + ": destination is a selected source; left untouched");
    if ((st.st_mode & 0044) != 0044) {
      struct stat parent;
      if (stat(ParentLocation(dst).c_str(), &parent))
        Fail(dst);
      CheckDestinationDevice(parent.st_dev);
      // This driver supplies mount-wide access bits, not per-entry ACLs.
      // Private data requires per-entry enforcement; refuse before creating
      // a directory, temporary file, or reserved final name.
      if (backingDevices.at(parent.st_dev).fuseExfat)
        throw std::runtime_error(src + ": this exFAT driver cannot store private per-entry permissions; source retained.");
    }
    bool keepBoth = false, backupReplace = false;
    const auto offer = approvedMatches.find(src);
    const bool pendingKeep = offer != approvedMatches.end() && offer->second.keepBoth &&
                             offer->second.destination == dst;
    if ((retryConflict || pendingKeep) &&
        (!existed || !S_ISREG(st.st_mode) || !S_ISREG(before.st_mode))) {
      // A vanished target isn't an ordinary new-file copy, and two
      // replacements that are now directories aren't an approved merge.
      if (pendingKeep) approvedMatches.erase(offer);
      if (!existed) before.st_size = -1;
      if (!ChooseSeparate(src, dst, st, before, "Previewed file pair changed"))
        return false;
      keepBoth = true;
      existed = false;
    }
    if (S_ISDIR(st.st_mode)) {
      if (existed && !S_ISDIR(before.st_mode))
        throw std::runtime_error(
            dst + ": destination is not a directory; not replaced");
      const auto parentPath = ParentLocation(dst);
      struct stat parentIdentity;
      if (stat(parentPath.c_str(), &parentIdentity))
        Fail(parentPath);
      PinnedDirectory parent(parentPath, parentIdentity.st_dev,
                             parentIdentity.st_ino, true);
      CheckDestinationDevice(parentIdentity.st_dev);
      RequireNtfsPermissions(parent, parentIdentity.st_dev, st, dst);
      if (existed) {
        const auto reason = DirectoryConflict(before, src, dst, parent);
        if (!reason.empty()) {
          if (!ChooseSeparate(src, dst, st, before, reason))
            return false;
          existed = false; // Exclusive mkdir below also guards the proposed name.
        }
      }
      if (ExtToBfsCopy(st.st_dev, parentIdentity.st_dev)) {
        // Reject unreadable metadata (including an unrepresentable native ACL)
        // before publishing children. A merge never writes the existing folder's attributes.
        if (existed) {
          Attributes(src, dst, true);
        } else {
          BNode node(src.c_str());
          char name[B_ATTR_NAME_LENGTH];
          status_t status = node.InitCheck();
          if (status != B_OK)
            throw FilesystemError(src, status, st.st_dev);
          while ((status = node.GetNextAttrName(name)) == B_OK)
            Check();
          if (status != B_ENTRY_NOT_FOUND)
            throw FilesystemError(src, status, st.st_dev, src + ": could not enumerate attributes");
        }
      }
      // Merge directories, but never traverse destination symbolic links.
      if (!existed) {
        if (mkdirat(parent.Descriptor(), Leaf(dst).c_str(), 0700)) {
          const int error = errno;
          NoteUncertainMoveMutation(src, dst, error);
          throw FilesystemError(dst, error);
        }
        ++mutations;
        if (fstatat(parent.Descriptor(), Leaf(dst).c_str(), &before,
                    AT_SYMLINK_NOFOLLOW) || !S_ISDIR(before.st_mode))
          throw std::runtime_error(dst + ": new destination folder changed");
      }
      parent.Verify();
      PinnedDirectory directory(dst, before.st_dev, before.st_ino);
      CheckDestinationDevice(before.st_dev);
      CheckDestinationDevice(parentIdentity.st_dev);
      try {
        CheckCreationAccess(directory.Descriptor(), before, st, dst, existed);
      } catch (const std::runtime_error &) {
        if (!existed) {
          auto &row = Outcome(src, dst);
          row.status = "partial";
          row.detail = "Created an empty destination folder; no source content was written.";
        }
        throw;
      }
      const bool ntfsDirectory = NtfsCopy(before.st_dev);
      const bool ntfsParent = NtfsCopy(parentIdentity.st_dev);
      directoryClaims.emplace(Key(before), src);
      copyDirectories.push_back({src, dst, st, before});
      struct DirectoryScope {
        DirectoryStack &stack;
        ~DirectoryScope() { stack.pop_back(); }
      } scope{copyDirectories};
      // A merge keeps the destination folder's own metadata. Never remove
      // the source folder on Move if that would discard a distinct attribute.
      if (existed && !deferCompletion && (before.st_mode & 0077 & ~st.st_mode))
        throw std::runtime_error(dst + ": destination folder grants access not present on the source. "
                                "Nothing was added here. Choose a separate destination.");
      if (existed && deferCompletion) {
        VerifyMoveMetadata(st, before, dst);
        Attributes(src, dst, true);
      }
      bool complete = true;
      Dir dir(opendir(src.c_str()), closedir);
      if (!dir)
        Fail(src);
      while (auto e = NextEntry(dir.get(), src)) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, ".."))
          continue;
        auto childDestination = Join(dst, e->d_name);
        try {
          if (!Copy(Join(src, e->d_name), childDestination, depth + 1))
            complete = false;
        } catch (const RemovableCopyInterrupted &) {
          throw; // Volume gone: no further children can succeed.
        } catch (const std::runtime_error &childError) {
          // Copy() already called Problem() and recorded the per-entry
          // outcome before rethrowing. Continue with the next sibling
          // so that a single unreadable file does not abandon the rest
          // of the directory tree.
          complete = false;
          AddError(childError.what());
          if (h.fileFailed)
            h.fileFailed(Join(src, e->d_name), childError.what());
        }
      }
      Tick(src);
      Guard();
      if (!existed) {
        SetMoveOwner(directory.Descriptor(), st, dst);
        const bool useSourceMode =
            OrdinaryAttributes(src, dst, dirfd(dir.get()), directory.Descriptor(),
                               st.st_dev, before.st_dev);
        GuardSourceDirectories();
        if (useSourceMode) {
          if (!SetCopyMode(directory.Descriptor(), st.st_mode, before.st_dev, dst))
            PermissionNotice(src);
          else if (st.st_mode & 0077)
            copyDirectories.back().expandedDirectory = directory.Descriptor();
        }
        struct timespec times[2] = {st.st_atim, st.st_mtim};
        if (futimens(directory.Descriptor(), times))
          Fail(dst);
      }
      struct stat expected;
      if (lstat(dst.c_str(), &expected))
        Fail(dst);
      VerifyMoveMetadata(st, expected, dst);
      Guard();
      parent.Verify();
      try {
        const bool flushed = FlushDestination(directory, expected.st_dev, false, ntfsDirectory);
        CheckDestinationDevice(parentIdentity.st_dev);
        const bool parentFlushed = FlushDestination(parent, parentIdentity.st_dev, false, ntfsParent);
        if (!flushed || !parentFlushed)
          DurabilityNotice(src);
        directory.Verify();
      } catch (const Cancelled &) {
        auto &row = Outcome(src, dst);
        row.status = "published-flush-failed";
        row.detail = "Cancelled during directory finalization; durability after restart is unknown.";
        throw;
      } catch (const std::runtime_error &) {
        Outcome(src, dst).status = "published-flush-failed";
        throw;
      }
      Guard();
      if (complete)
        Done(src, dst, expected);
      return complete;
    }
    if (!S_ISREG(st.st_mode) && !S_ISLNK(st.st_mode))
      throw std::runtime_error(src + ": special files are not copied");
    if (existed && S_ISDIR(before.st_mode))
      throw std::runtime_error(dst +
                               ": a directory cannot be replaced by a file");
    // No write is possible after Skip All. Inspect the stored spelling only
    // for conflicts where a replacement or separate name is still possible.
    if (existed && skipAll) {
      ++result.skipped;
      return false;
    }
    const auto parentPath = ParentLocation(dst);
    struct stat parentIdentity;
    if (lstat(parentPath.c_str(), &parentIdentity))
      Fail(parentPath);
    const auto &expectedParent = guardedJob->expectedDestination;
    const bool archivePublication = !guardedJob->expectedArchiveSets.empty() &&
        parentPath == guardedJob->destination && expectedParent.device >= 0;
    if ((comparedFile || archivePublication) &&
        (parentIdentity.st_dev != expectedParent.device || parentIdentity.st_ino != expectedParent.inode))
      throw std::runtime_error(parentPath + ": selected destination folder was replaced");
    PinnedDirectory parentDirectory(parentPath, parentIdentity.st_dev,
                                    parentIdentity.st_ino);
    if (existed) {
      const auto prior = publishedFiles.find(Key(before));
      std::string reason;
      if (prior != publishedFiles.end())
        reason = dst + ": already delivered from " + prior->second;
      else if (!parentDirectory.HasExactLeaf(Leaf(dst)))
        reason = dst + ": replacement name does not match a confirmed directory entry";
      if (!reason.empty()) {
        if (replacement) throw std::runtime_error(reason);
        if (!ChooseSeparate(src, dst, st, before, reason, &kept))
          return false;
        keepBoth = true;
        existed = false;
      } else {
        if (PlainCopy()) {
          CheckDestinationDevice(before.st_dev);
          if (NtfsCopy(before.st_dev))
            throw std::runtime_error(dst + ": NTFS directory durability is unavailable; "
                                         "existing files were left untouched. Copy to an unused name.");
        }
        const bool offerBackup = PlainCopy() && !guardedJob->adapterStage &&
            !deferred && (!comparedFile || replacement) && !retryConflict && !partialCopy && !depth &&
            guardedJob->sources.size() == 1 && guardedJob->expectedArchiveSets.empty() &&
            guardedJob->resumeSources.empty() && S_ISREG(st.st_mode) && S_ISREG(before.st_mode) &&
            before.st_uid == geteuid() && before.st_nlink == 1 &&
            backingDevices.at(st.st_dev).fixedLocalBfs && backingDevices.at(before.st_dev).fixedLocalBfs;
        if (replacement) {
          if (!offerBackup)
            throw std::runtime_error(dst + ": this file cannot be updated with a verified local backup.");
          backupReplace = true;
        } else if (!Allow(dst, src, st, before, keepBoth, kept, offerBackup, backupReplace))
          return false;
        if (keepBoth)
          existed = false;
      }
    }
    if (keepBoth)
      Outcome(src, dst);
    CheckDestinationDevice(parentIdentity.st_dev);
    RequireNtfsPermissions(parentDirectory, parentIdentity.st_dev, st, dst);
    Guard();
    const int parent = parentDirectory.Descriptor();
    if (fat32Destination >= 0 && fat32Destination == parentIdentity.st_dev && S_ISREG(st.st_mode)) {
      // A conflict question or an earlier selected copy may have taken time.
      struct stat current;
      if (lstat(src.c_str(), &current)) Fail(src);
      CheckFat32File(src, dst, current, parentIdentity.st_dev);
      if (!SameEntry(st, current)) {
        if (kept) throw StaleKeepBoth();
        throw std::runtime_error(src + ": source changed before copying");
      }
    }
    const auto &sourceVolume = backingDevices.at(st.st_dev);
    const auto &targetVolume = backingDevices.at(parentIdentity.st_dev);
    const bool fixedBfs = sourceVolume.fixedLocalBfs && targetVolume.fixedLocalBfs;
    // Rename the staging file directly when both endpoints are fixed BFS volumes
    // and no step needs to re-read staging bytes for verification or receipt
    // capture. This halves disk I/O for the common same-volume BFS copy (B2.2).
    const bool renameEligible =
        S_ISREG(st.st_mode) && fixedBfs && PlainCopy() && !guardedJob->adapterStage &&
        !existed && !keepBoth && !replacement && !partialCopy &&
        !newFileDigest && !comparedFile &&
        !sourceVolume.removable && !targetVolume.removable &&
        !h.captureReceipt && !h.strictCopy;
    // Rename the staging file over the freed destination name when backup +
    // capture has already removed the original from the target directory.
    // This avoids the PublishNewFile double-write for the compare-and-replace
    // path (B2.3). The destination name is vacant after capturedOriginal->Take().
    const bool replaceEligible =
        S_ISREG(st.st_mode) && replacement && backupReplace && fixedBfs &&
        PlainCopy() && !guardedJob->adapterStage && !partialCopy &&
        !sourceVolume.removable && !targetVolume.removable &&
        !h.captureReceipt && !h.strictCopy;
    const bool publishNewFile =
        S_ISREG(st.st_mode) && (existed || keepBoth || !h.privateStaging) &&
        !renameEligible && !replaceEligible;
    const bool eligible = PlainCopy() && !guardedJob->adapterStage && !deferred &&
        guardedJob->sources.size() == 1 && !depth && !existed && !keepBoth &&
        !retryConflict && S_ISREG(st.st_mode) && fixedBfs;
    if (partialCopy && (!eligible || src != partialCopy->source || dst != partialCopy->destination ||
        Key(parentIdentity) != Key(partialCopy->parentIdentity)))
      throw std::runtime_error("Reviewed partial copy no longer has its original local destination.");
    const bool allowCheckpoint = eligible && !comparedFile && st.st_size >= kLargeBfsCopySize;
    // Check again in the normal worker after destination admission. A
    // known shortage does not even create a recovery record or a part.
    if (allowCheckpoint)
      RequireNewBfsCopySpace(st.st_size, ReadStagingSpace(parent));
    else if (!partialCopy && !StagingSpaceAvailable(parent, 0))
      Fail(parentPath);
    const bool useJournalSlot = !copyPlanId.empty() && PlainCopy() && !depth && !existed &&
        !keepBoth && !retryConflict && fixedBfs && S_ISREG(st.st_mode);
    RecoveryRecord recovery = partialCopy ? RecoveryRecord(*partialCopy)
        : RecoveryRecord("copy", parentPath, ".listi-copy-", src, dst, {}, copyPlanId,
                         useJournalSlot ? &reusableJournal : nullptr);
    const auto &tmp = recovery.Stage();
    const auto leaf = Leaf(tmp);
    FD out(-1), stagedInput(-1), stageLock(-1);
    std::unique_ptr<HeldEntry> backupHolder, capturedOriginal;
    bool uncertainCapture = false;
    std::optional<VerifiedBfsBackup> backup;
    BNode stagedMetadata;
    struct stat stagingIdentity{};
    bool bound = false, published = false, retainedCheckpoint = false;
    ResumeCounts resumeCounts;
    const bool measure = !partialCopy && h.activeCopyClock && PlainCopy() && S_ISREG(st.st_mode);
    const int64_t started = measure ? h.activeCopyClock() : 0;
    try {
      if (S_ISLNK(st.st_mode)) {
        char link[PATH_MAX];
        const auto n = readlink(src.c_str(), link, sizeof(link));
        if (n < 0 || size_t(n) == sizeof(link))
          Fail(src);
        link[n] = 0;
        if (symlinkat(link, parent, leaf.c_str()) ||
            fstatat(parent, leaf.c_str(), &stagingIdentity, AT_SYMLINK_NOFOLLOW))
          Fail(tmp);
      } else {
        out.n = openat(parent, leaf.c_str(), O_RDWR | O_NOFOLLOW | O_CLOEXEC |
                       (partialCopy ? O_NONBLOCK : O_CREAT | O_EXCL), 0600);
        if (out.n < 0 && recoverableMove && backingDevices.at(parentIdentity.st_dev).fat) {
          const int createError = errno;
          fs_info info{};
          if ((createError == EROFS || createError == B_NOT_ALLOWED || createError == EACCES) &&
              fs_stat_dev(parentIdentity.st_dev, &info) == 0 && (info.flags & B_FS_IS_READONLY))
            throw std::runtime_error(parentPath + ": destination volume is mounted read-only. Original retained.");
          errno = createError;
        }
        if (out.n < 0 || fstat(out.n, &stagingIdentity))
          Fail(tmp);
      }
      if (partialCopy || allowCheckpoint) {
        // Keep the lock after the copy descriptor closes and through publication.
        if (flock(out.n, LOCK_EX | LOCK_NB) == 0)
          stageLock.n = std::exchange(out.n, -1);
        if (stageLock.n >= 0)
          out.n = dup(stageLock.n);
        if (stageLock.n >= 0 && out.n < 0)
          Fail(tmp);
      }
      if (partialCopy) {
        if (stageLock.n < 0 || !S_ISREG(stagingIdentity.st_mode) ||
            stagingIdentity.st_crtime != partialCopy->stageIdentity.st_crtime ||
            FileRevisionKey(stagingIdentity) != partialCopy->stageRevision)
          throw std::runtime_error("Copy part is busy or changed. Check local paths again.");
        recovery.ConfirmCopyCheckpoint(*partialCopy);
        RequirePartialResumeSpace(st.st_size, stagingIdentity.st_size, ReadStagingSpace(parent));
        retainedCheckpoint = true;
      }
      bound = true;
      if (!partialCopy)
        recovery.Advance(RecoveryPhase::Writing, &stagingIdentity);
      CheckDestinationDevice(stagingIdentity.st_dev);
      if (out.n >= 0)
        CheckCreationAccess(out.n, stagingIdentity, st, tmp);
      if (publishNewFile) {
        // Keep an independent read descriptor before copying source permissions
        // onto the stage; those permissions may prevent a later open.
        stagedInput.n = openat(parent, leaf.c_str(), O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
        struct stat pinned;
        if (stagedInput.n < 0 || fstat(stagedInput.n, &pinned))
          Fail(tmp, stagingIdentity.st_dev);
        if (pinned.st_dev != stagingIdentity.st_dev || pinned.st_ino != stagingIdentity.st_ino)
          throw std::runtime_error(tmp + ": could not pin staging file");
        // FAT only synthesizes attributes from the stage's temporary name.
        const auto &stageVolume = backingDevices.at(pinned.st_dev);
        const bool probeStage = (PlainCopy() && stageVolume.userland) ||
            (recoverableMove && (stageVolume.userland || stageVolume.ntfs || stageVolume.fat));
        const bool stageHasNoAttributes = probeStage && !stageVolume.attributes &&
            AttributeDirectoryUnsupported(stagedInput.n, tmp);
        const bool syntheticFatStage = recoverableMove && stageVolume.fat && !stageVolume.attributes;
        if (!syntheticFatStage && !stageHasNoAttributes && !FatCopy(pinned.st_dev) &&
            !NtfsAttributesUnavailable(stagedInput.n, pinned.st_dev, tmp)) {
          auto status = stagedMetadata.SetTo(tmp.c_str());
          if (status == B_OK)
            status = stagedMetadata.GetStat(&pinned);
          CheckHardError(tmp, status, stagingIdentity.st_dev);
          if (status != B_OK || pinned.st_dev != stagingIdentity.st_dev ||
              pinned.st_ino != stagingIdentity.st_ino)
            throw std::runtime_error(tmp + ": could not pin staging attributes");
        }
      }
      const bool ntfsStage = backingDevices.at(stagingIdentity.st_dev).ntfs;
      const bool ntfsPlainCopy = S_ISREG(st.st_mode) && PlainCopy() && ntfsStage;
      if (deferCompletion || guardedJob->copyForArchiveMove)
        RequireSameMoveVolume(guardedJob->expectedDestination.device,
                              stagingIdentity.st_dev);
      if (S_ISLNK(st.st_mode)) {
        if (UnlinksMoveSource() && !SameOwner(st, stagingIdentity) &&
            fchownat(parent, leaf.c_str(), st.st_uid, st.st_gid, AT_SYMLINK_NOFOLLOW))
          Fail(tmp, stagingIdentity.st_dev, "cannot preserve move link ownership");
        // BNode opens the link itself, including a dangling link.
        Attributes(src, tmp, false, -1, stagingIdentity.st_dev);
        struct timespec times[2] = {st.st_atim, st.st_mtim};
        if (utimensat(AT_FDCWD, tmp.c_str(), times, AT_SYMLINK_NOFOLLOW))
          Fail(tmp);
      } else {
        FD in(open(src.c_str(), O_RDONLY | O_NOFOLLOW | O_NONBLOCK));
        if (in.n < 0) {
          if (kept && (errno == ENOENT || errno == ELOOP)) throw StaleKeepBoth();
          Fail(src, st.st_dev);
        }
        struct stat opened;
        if (fstat(in.n, &opened))
          Fail(src, st.st_dev);
        CheckFat32File(src, dst, opened, stagingIdentity.st_dev);
        if (!S_ISREG(opened.st_mode) || !SameEntry(opened, st)) {
          if (kept) throw StaleKeepBoth();
          throw std::runtime_error(src + ": source changed before copying");
        }
        Sha256 sourceDigest;
        auto *digest = deferred ? &sourceDigest : nullptr;
        auto copyAttributes = [&] {
          return OrdinaryAttributes(src, tmp, in.n, out.n, st.st_dev,
                                    stagingIdentity.st_dev);
        };
        auto beginPayload = [&] {
          if (!h.beginCopyPayload) return;
          const bool shared = backingDevices.at(st.st_dev).shared ||
                              backingDevices.at(stagingIdentity.st_dev).shared;
          h.beginCopyPayload(shared ? -1 : stagingIdentity.st_dev);
        };
        const bool removableSource =
            backingDevices.at(st.st_dev).removable;
        if (removableSource || backingDevices.at(stagingIdentity.st_dev).removable) {
          SetMoveOwner(out.n, st, tmp);
          const bool useSourceMode = copyAttributes();
          // No filename is passed to the worker: only this queue thread can
          // replace the final target, after checking both identities again.
          const std::function<void(size_t)> checkpoint = [&](size_t bytes) {
            if (removableSource)
              CheckSourceDevice(st.st_dev);
            CheckDestinationDevice(stagingIdentity.st_dev);
            if (bytes)
              Tick(src, bytes);
            else
              Check();
          };
          // If cancellation leaves a kernel call pending, suspend the
          // removable endpoint even when devfs still shows it attached.
          const auto &endpoint = backingDevices.at(
              removableSource ? st.st_dev : stagingIdentity.st_dev);
          interruptedFolder = endpoint.mount.empty()
                                  ? (removableSource ? ParentLocation(guardedSource)
                                                     : guardedJob->destination)
                                  : endpoint.mount;
          auto permissions = StagingPermissions::Preserve;
          if (!useSourceMode)
            permissions = StagingPermissions::KeepCreationMode;
          else if (ntfsPlainCopy && !PrivateAccess(st.st_mode))
            permissions = StagingPermissions::PreserveIfSupported;
          bool modeSet;
          try {
            beginPayload();
            modeSet = WriteRemovableStagingFile(
                std::exchange(in.n, -1), std::exchange(out.n, -1), st,
                checkpoint, true, permissions, ntfsStage, digest);
          } catch (const RemovableCopyInterrupted &failure) {
            if (!failure.folder.empty())
              throw; // The devfs checkpoint already identified its endpoint.
            const bool pending = failure.endpoint == TransferEndpoint::Unknown;
            std::string affected;
            auto suspend = [&](dev_t device, const std::string &path, TransferEndpoint side) {
              const auto &volume = backingDevices.at(device);
              if (!volume.watchable || (!pending && failure.endpoint != side &&
                                         failure.endpoint != TransferEndpoint::Both))
                return;
              const auto &root = volume.mount.empty() ? path : volume.mount;
              InterruptedVolumes().Block(root, device);
              if (affected.empty())
                affected = root;
            };
            suspend(st.st_dev, src, TransferEndpoint::Source);
            suspend(stagingIdentity.st_dev, tmp, TransferEndpoint::Destination);
            if (affected.empty())
              throw std::runtime_error(failure.what()); // Failure on an independent local disk.
            throw RemovableCopyInterrupted(failure.what(), affected);
          }
          interruptedFolder.clear();
          if (!modeSet)
            PermissionNotice(src);
        } else {
          beginPayload();
          if (partialCopy) {
            if (Exists(dst))
              throw std::runtime_error(dst + ": destination now exists; not replaced");
            const auto initial = stagingIdentity.st_size;
            Tick(src, initial);
            resumeCounts = ResumeCopyPart(in.n, out.n, partialCopy->checkpoint,
                partialCopy->stageRevision, [&] { Check(); }, [&](size_t bytes) { Tick(src, bytes); },
                [&] {
                  RequirePartialResumeSpace(opened.st_size, initial, ReadStagingSpace(parent));
                });
          } else {
            const auto checkpointAt = st.st_size / 4;
            off_t written = 0;
            std::function<void(size_t)> afterWrite;
            if (stageLock.n >= 0) {
              afterWrite = [&](size_t bytes) {
                written += bytes;
                if (!retainedCheckpoint && written >= checkpointAt) {
                  Check();
                  if (fsync(parent)) Fail(parentPath, stagingIdentity.st_dev);
                  recovery.SaveCopyCheckpoint(CaptureCopyCheckpoint(
                      in.n, out.n, FileRevisionKey(opened), [&] { Check(); }));
                  retainedCheckpoint = true;
                }
              };
            }
            std::function<void()> checkSpace;
            if (allowCheckpoint) {
              checkSpace = [&] {
                // Other writers might have consumed space since the empty
                // stage was created. The normal stage cleanup still applies.
                RequireNewBfsCopySpace(opened.st_size, ReadStagingSpace(parent));
              };
            }
            CopyBytes(in.n, out.n, src, tmp, true, st.st_dev, stagingIdentity.st_dev,
                      digest, afterWrite, checkSpace);
          }
          struct stat after;
          if (fstat(in.n, &after))
            Fail(src, st.st_dev);
          if (!SameEntry(after, st)) {
            if (kept) throw StaleKeepBoth();
            throw std::runtime_error(src + ": source changed while copying");
          }
          if (retainedCheckpoint) Check();
          SetMoveOwner(out.n, st, tmp);
          const bool useSourceMode = copyAttributes();
          GuardSourceDirectories();
          if (useSourceMode && !SetCopyMode(out.n, st.st_mode, stagingIdentity.st_dev, tmp))
            PermissionNotice(src);
          CheckDestinationDevice(stagingIdentity.st_dev);
          SyncCopiedFile(out.n, st, tmp, ntfsStage);
        }
        if (deferred && sourceDigest.Finish() != deferred->Source(src).digest)
          throw std::runtime_error(src + ": contents changed; backup not published.");
      }
      Check();
      struct stat current;
      if (lstat(src.c_str(), &current)) {
        if (kept && errno == ENOENT) throw StaleKeepBoth();
        Fail(src, st.st_dev);
      }
      if (!SameEntry(current, st)) {
        if (kept) throw StaleKeepBoth();
        throw std::runtime_error(src + ": source changed before commit");
      }
      struct stat staged;
      if (fstatat(parent, leaf.c_str(), &staged, AT_SYMLINK_NOFOLLOW))
        Fail(tmp, stagingIdentity.st_dev);
      if (staged.st_dev != stagingIdentity.st_dev ||
          staged.st_ino != stagingIdentity.st_ino)
        throw std::runtime_error(tmp + ": staging file changed");
      VerifyMoveMetadata(st, staged, tmp);
      if (S_ISREG(st.st_mode) && staged.st_size != st.st_size)
        throw std::runtime_error(src + ": copied size does not match the source");
      if (out.n >= 0 && close(std::exchange(out.n, -1)))
        Fail(tmp);
      CheckDestinationDevice(stagingIdentity.st_dev);
      struct stat namedParent;
      if (lstat(parentPath.c_str(), &namedParent))
        Fail(parentPath, parentIdentity.st_dev);
      if (namedParent.st_dev != parentIdentity.st_dev ||
          namedParent.st_ino != parentIdentity.st_ino)
        throw std::runtime_error(parentPath + ": destination folder changed");
      if (fatFileMove && !sourceMime.empty() && !copyInstead &&
          !ProbeFatName(parentDirectory, tmp, dst, stagingIdentity.st_dev))
        OfferFatCopy(src, dst, "BEOS:TYPE");
      if (partialCopy && Exists(dst))
        throw std::runtime_error(dst + ": destination now exists; not replaced");
      if (backupReplace) {
        backupHolder = std::make_unique<HeldEntry>(parent, parentPath, Leaf(dst), "",
                                                   HeldEntry::Access::VisibleBackup);
        retrySource = {};
        ++mutations; // Even a cancelled confirmation leaves the backup on disk.
        backup = SaveBfsRevision(parent, Leaf(dst), before, *backupHolder, h);
        auto &row = Outcome(src, dst);
        row.status = "partial";
        row.detail = "Verified backup: " + backup->path + ". No new destination published.";
        CopyConflict confirm{src, dst, "", st.st_size, before.st_size,
                             st.st_mtime, before.st_mtime, true, {}, {}};
        confirm.offerBackup = true;
        confirm.verifiedBackup = backup->path;
        if (replacement) {
          // The comparison confirmation authorized this exact pair and backup.
          // Verify the two retained byte streams before displacing the old name.
          struct stat saved;
          if (lstat(backup->path.c_str(), &saved)) Fail(backup->path);
          VerifyComparedBytes(backup->path, saved, replacement->targetDigest);
          VerifyComparedBytes(tmp, staged, replacement->sourceDigest);
          VerifyComparedBytes(src, st, replacement->sourceDigest);
          Check();
        } else if (h.copyConflict(confirm) != Decision::BackupReplace)
          throw Cancelled();
        parentDirectory.Verify();
        backup->Verify();
        if (lstat(src.c_str(), &current) || !SameEntry(current, st))
          throw std::runtime_error(src + ": source changed after backup; not published.");
        if (!StagingSpaceAvailable(parent, staged.st_size)) Fail(dst);
      }
      if (newFileDigest) {
        VerifyComparedBytes(tmp, staged, *newFileDigest);
        VerifyComparedBytes(src, st, *newFileDigest);
      }
      recovery.PrepareCopyPublication();
      Guard();
      struct stat currentTarget;
      if (fstatat(parent, leaf.c_str(), &currentTarget, AT_SYMLINK_NOFOLLOW))
        Fail(tmp, stagingIdentity.st_dev);
      if (currentTarget.st_dev != stagingIdentity.st_dev ||
          currentTarget.st_ino != stagingIdentity.st_ino)
        throw std::runtime_error(tmp + ": staging identity changed before publication");
      if (backup) {
        parentDirectory.RequireExactLeaf(Leaf(dst));
        // Do not capture over a predictable name in the visible backup directory:
        // it has been open to its owner for the entire confirmation dialog.
        capturedOriginal = std::make_unique<HeldEntry>(backupHolder->DirectoryDescriptor(),
            backupHolder->DirectoryPath(), Leaf(dst), "", HeldEntry::Access::BackupOriginal);
        capturedOriginal->Take(before, &uncertainCapture, parent);
        capturedOriginal->Flush({});
        parentDirectory.Flush();
        Outcome(src).detail = "Verified backup: " + backup->path +
            ". Captured entry: " + capturedOriginal->Location() + ".";
      }
      if (publishNewFile) {
        try {
          staged = PublishNewFile(src, dst, tmp, parentDirectory, stagedInput,
                                  stagedMetadata, staged, published, ntfsPlainCopy, st.st_dev, kept,
                                  replacement ? replacement->sourceDigest :
                                  newFileDigest ? *newFileDigest : resumeCounts.verifiedSha256);
        } catch (...) {
          auto &row = Outcome(src);
          if (published && row.status == "partial")
            row.detail = "The new destination may be incomplete: " + dst + ". " +
                         UnconfirmedStage(tmp);
          throw;  // Keep the original I/O or cancellation classification.
        }
      } else {
        CommitUnusedName(tmp, dst, staged, parentDirectory, false, &src);
      }
      published = true;
      publishedFiles.emplace(Key(staged), src);
      bool flushed = false;
      try {
        flushed = FlushDestination(parentDirectory, stagingIdentity.st_dev,
                                   false, ntfsPlainCopy);
      } catch (const RemovableCopyInterrupted &) {
        ++mutations;
        Outcome(src, dst).status = "published-flush-failed";
        throw;
      } catch (const Cancelled &) {
        ++mutations;
        auto &row = Outcome(src, dst);
        row.status = "published-flush-failed";
        row.detail = "Published before cancellation; durability after restart is unknown.";
        throw;
      } catch (const std::runtime_error &error) {
        ++mutations;
        Outcome(src, dst).status = "published-flush-failed";
        CheckRemovableFailure(error);
        throw std::runtime_error(dst + ": published, but its parent directory "
                                 "was not flushed. " + error.what());
      }
      try {
        // Retire only after directory durability is acknowledged. If the
        // driver cannot do that, leave a review record even on successful I/O.
        if (flushed)
          recovery.Retire();
        else {
          recovery.Advance(RecoveryPhase::Published);
          Outcome(src, dst).deliveredSha256.clear();
          DurabilityNotice(src);
        }
      } catch (const std::exception &error) {
        ++mutations;
        Outcome(src, dst).status = "published-recovery-pending";
        throw std::runtime_error(dst + ": published, but recovery bookkeeping failed: " + error.what());
      }
      Done(src, dst, staged);
      if (partialCopy) {
        auto &detail = Outcome(src, dst).detail;
        if (!detail.empty()) detail += " ";
        detail += "Source suffix: " + std::to_string(resumeCounts.payloadBytes) +
            " bytes; verification reads: " +
            std::to_string(resumeCounts.verificationBytes + uint64_t(staged.st_size) * 2) +
            " bytes; exclusive publication: " + std::to_string(staged.st_size) + " bytes.";
      }
      if (measure && staged.st_size > 0) {
        const auto elapsed = h.activeCopyClock() - started;
        if (staged.st_dev != guardedJob->expectedDestination.device ||
            backingDevices.at(staged.st_dev).path.empty() || elapsed <= 0 ||
            staged.st_size > INT64_MAX - result.deliveredCopyBytes ||
            elapsed > INT64_MAX - result.activeCopyUsecs)
          result.unusableCopyTiming = true;
        else {
          result.deliveredCopyBytes += staged.st_size;
          result.activeCopyUsecs += elapsed;
        }
      }
      if (kept) {
        auto &detail = Outcome(src, dst).detail;
        if (!detail.empty()) detail += " ";
        detail += std::string("Kept both by rule: ") + LabelsFor(kept->rule).matched + ".";
      }
    } catch (const PartialResumeSpaceError &) {
      // The estimate refused before the first change. Leave the saved
      // journal byte-for-byte unchanged, not marked as an attempted write.
      throw;
    } catch (const RemovableCopyInterrupted &error) {
      retrySource = {};
      if (!partialCopy || bound) recovery.NoteFailure(false);
      // The mount may still answer cached lookups or hang on cleanup. Never
      // remove a similarly named stage by path on a reconnected disk.
      if (bound && !published)
        throw RemovableCopyInterrupted(UnconfirmedStage(tmp) + ". " + error.what(), error.folder);
      throw;
    } catch (...) {
      if (backupHolder) {
        auto &row = Outcome(src);
        row.status = row.status == "unprocessed" ? "partial" : row.status;
        const auto note = backup ? "Verified backup: " + backup->path :
            "Backup not confirmed; inspect " + backupHolder->DirectoryPath();
        if (row.detail.find(note) == std::string::npos) row.detail += " " + note + ".";
        if (capturedOriginal && (capturedOriginal->HasEntry() || uncertainCapture) &&
            row.detail.find(capturedOriginal->Location()) == std::string::npos)
          row.detail += " Inspect possible captured entry: " + capturedOriginal->Location() + ".";
      }
      if (published) retrySource = {};
      bool cancelled = false;
      try { throw; }
      catch (const Cancelled &) { cancelled = true; }
      catch (const std::runtime_error &error) {
        try {
          CheckRemovableFailure(error);
        } catch (const RemovableCopyInterrupted &lost) {
          retrySource = {};
          if (!partialCopy || bound) recovery.NoteFailure(false);
          if (bound && !published)
            throw RemovableCopyInterrupted(UnconfirmedStage(tmp) + ". " + lost.what(), lost.folder);
          throw;
        }
      } catch (...) {}
      if (!partialCopy || bound) recovery.NoteFailure(cancelled);
      const auto device = backingDevices.find(stagingIdentity.st_dev);
      if (device != backingDevices.end() && device->second.removable) {
        try {
          CheckDestinationDevice(stagingIdentity.st_dev);
        } catch (const RemovableCopyInterrupted &lost) {
          if (bound && !published)
            throw RemovableCopyInterrupted(UnconfirmedStage(tmp) + ". " + lost.what(), lost.folder);
          throw;
        }
      }
      struct stat current;
      if (partialCopy || (retainedCheckpoint && !published)) {
        // A later check revalidates the record and stage; never clean up a
        // reviewed stage on refusal or cancel. Publishing state stays ambiguous.
        retrySource = {};
        if (bound && !published) UnconfirmedStage(tmp);
        throw;
      }
      if (!published) {
        // Release every descriptor owned by this transfer before attempting
        // to unlink an unpublished userspace-filesystem stage.
        if (device != backingDevices.end() && device->second.userland) {
          stagedMetadata.Unset();
          for (FD *descriptor : {&out, &stagedInput}) {
            if (descriptor->n >= 0 && close(std::exchange(descriptor->n, -1)))
              AddError(tmp + ": closing staging descriptor failed: " + strerror(errno));
          }
        }
        bool absent = false;
        if (!fstatat(parent, leaf.c_str(), &current, AT_SYMLINK_NOFOLLOW)) {
          absent = bound && current.st_dev == stagingIdentity.st_dev &&
                   current.st_ino == stagingIdentity.st_ino &&
                   !unlinkat(parent, leaf.c_str(), 0);
        } else {
          absent = errno == ENOENT;
        }
        if (absent) {
          bool removalFlushed = false;
          try {
            CheckDestinationDevice(parentIdentity.st_dev);
            FlushDestination(parentDirectory, parentIdentity.st_dev, true);
            removalFlushed = true;
            recovery.Retire();
          } catch (const RemovableCopyInterrupted &error) {
            retrySource = {};
            if (bound)
              throw RemovableCopyInterrupted(UnconfirmedStage(tmp) + ". " + error.what(), error.folder);
            throw;
          } catch (const std::exception &error) {
            retrySource = {};
            const auto context = !removalFlushed && bound ? UnconfirmedStage(tmp) : tmp;
            AddError(context + ": " + error.what() +
                     (removalFlushed ? "" : " Staging recovery record retained."));
          }
        } else if (bound) {
          retrySource = {};
          AddError(UnconfirmedStage(tmp) + ". Cleanup could not verify or remove the original entry.");
        } else {
          retrySource = {};
          AddError(tmp + ": temporary entry ownership unverified; left untouched.");
        }
      }
      throw;
    }
    return true;
  }
  PinnedDirectory PinParent(const std::string &folder, NodeIdentity expected = {}) {
    if (expected.device < 0) {
      struct stat current;
      if (stat(folder.c_str(), &current))
        Fail(folder);
      return PinnedDirectory(folder, current.st_dev, current.st_ino, true);
    }
    return PinnedDirectory(folder, expected.device, expected.inode, true);
  }
  void FlushPublishedName(const std::string &source, const std::string &destination,
                          const PinnedDirectory &parent,
                          const PinnedDirectory *oldParent = nullptr) {
    Outcome(source, destination).status = "published-flush-failed";
    try {
      parent.Flush();
      if (oldParent)
        oldParent->Flush();
    } catch (const RemovableCopyInterrupted &error) {
      Outcome(source).detail = error.what();
      InterruptedVolumes().Block(error.folder);
      result.interruptedCopyFolder = error.folder;
      throw;
    } catch (const std::runtime_error &error) {
      const std::string message = destination + ": name change already applied; check the "
                                  "destination before retrying. " + error.what();
      Outcome(source).detail = message;
      CheckRemovableFailure(error);
      throw std::runtime_error(message);
    }
  }
  bool captureHistory = false, triedHistoryTransfer = false;
  bool MayTransferHistoryPin() const {
    return !triedHistoryTransfer && !result.localHistoryUndo && h.reclaimFileHistoryBudget;
  }
  void RecordFileHistory(std::optional<LocalHistoryRow> &history, const struct stat &original) {
    if (history && history->pins->transient)
      triedHistoryTransfer = true;
    FinishFileHistory(history, original, result, h);
  }
  void MoveName(const Job &job, const std::string &source,
                const std::string &destination, const struct stat &original) {
    const auto folder = ParentLocation(destination);
    auto parent = PinParent(folder, job.expectedDestination);
    const auto fromFolder = ParentLocation(source);
    auto oldParent = PinParent(fromFolder);
    oldParent.Verify();
    auto history = captureHistory ? BeginFileHistory(source, destination, original, oldParent, parent,
                                        MayTransferHistoryPin())
                                  : std::nullopt;
    if (history) Check();
    CommitUnusedName(source, destination, original, parent, false, &source);
    if (RecordingMove()) Outcome(source, destination).status = "published; confirmation incomplete";
    if (S_ISDIR(original.st_mode))
      directoryClaims.emplace(Key(original), source);
    else
      publishedFiles.emplace(Key(original), source);
    FlushPublishedName(source, destination, parent, fromFolder == folder ? nullptr : &oldParent);
    RecordFileHistory(history, original);
    Outcome(source, destination).status = "moved";
  }
  void Execute(const Job &job) {
    guardedJob = &job;
    const bool named =
        job.action == Action::Duplicate || job.action == Action::Link ||
        (comparedFile && job.action == Action::Copy && !job.entryName.empty());
    for (const auto &source : job.sources) {
      std::string target;
      if (job.action == Action::Rename)
        target = job.destination;
      else if (named || job.action == Action::Copy || job.action == Action::Move)
        target = Join(job.destination, named ? job.entryName : Leaf(source));
      Outcome(source, target);
    }
    if (deferred) deferred->CheckSelection(job, h);
    try {
      GuardTransferSelection(job);
    } catch (const FilesystemError &error) {
      CheckRemovableFailure(error);
      throw;
    }

    captureHistory = h.captureFileHistory && !h.privateStaging && !job.adapterStage &&
        !job.copyForArchiveMove && (job.action == Action::Rename ||
        (job.action == Action::Move && std::all_of(job.sources.begin(), job.sources.end(),
          [&](const std::string &path) {
            auto found = job.expectedSources.find(path);
            return found != job.expectedSources.end() &&
                found->second.device == job.expectedDestination.device;
          })));
    if (!CheckFat32Selection(job)) return;
    if (job.action == Action::Rename) {
      const auto leaf = Leaf(job.destination);
      ValidateEntryLeaf(leaf);
      const auto &folder = job.destinationFolder;
      if (job.sources.size() != 1 || job.expectedSources.size() != 1 ||
          job.expectedDestination.device < 0 || folder.empty() || folder.front() != '/' ||
          job.sources.front() != Join(folder, Leaf(job.sources.front())) ||
          job.destination != Join(folder, leaf))
        throw std::runtime_error("Rename requires one selected entry and a new name in the same folder.");
    }
    if (named) {
      if (job.sources.size() != 1 || job.expectedSources.size() != 1 ||
          job.expectedDestination.device < 0 ||
          (!job.destinationFolder.empty() &&
           job.destinationFolder != job.destination))
        throw std::runtime_error(
            "Named entry operations require one guarded local source and destination.");
      ValidateNewEntryName(job.destination, job.entryName);
    }
    if (job.action == Action::MakeFile || job.action == Action::MakeDirectory) {
      const auto folder = job.destinationFolder.empty() ? ParentLocation(job.destination)
                                                        : job.destinationFolder;
      const auto leaf = Leaf(job.destination);
      ValidateEntryLeaf(leaf);
      if (folder.empty() || job.destination != Join(folder, leaf) ||
          (job.action == Action::MakeFile && job.expectedDestination.device < 0))
        throw std::runtime_error("Choose an available local folder and one entry name.");
      Outcome("", job.destination);
      Check();
      Guard();
      auto parent = PinParent(folder, job.expectedDestination);
      if (job.action == Action::MakeFile) {
        FD created(openat(parent.Descriptor(), leaf.c_str(),
                          O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0666));
        if (created.n < 0)
          Fail(job.destination);
        Outcome("").status = "created";
        if (fsync(created.n))
          Fail(job.destination + " created but not flushed");
      } else if (mkdirat(parent.Descriptor(), leaf.c_str(), 0755))
        Fail(job.destination);
      FlushPublishedName("", job.destination, parent);
      result.completed++;
      Outcome("").status = "completed";
      return;
    }
    if (h.saveCopyPlan && job.sources.size() > 1 &&
        resumeWitnesses.size() == job.sources.size() &&
        backingDevices.at(job.expectedDestination.device).localBfs &&
        std::all_of(backingDevices.begin(), backingDevices.end(), [](const auto &entry) {
          return entry.second.localBfs && !entry.second.removable;
        }))
      copyPlanId = h.saveCopyPlan(resumeWitnesses);
    for (auto &source : job.sources) {
      Check();
      if (!copyPlanId.empty()) h.beginPlannedRoot(source);
      ++startedRoots;
      copied.clear();
      recoverableMove = fatFileMove = copyInstead = false;
      sourceMime.clear();
      interruptedFolder.clear();
      deferCompletion = job.action == Action::Move;
      try {
        guardedSource = source;
        if (!job.resumeSources.empty()) comparedFile = &job.resumeSources.at(source);
        if (deferred) comparedFile = &deferred->Source(source).revision;
        const bool transfer = job.action == Action::Copy || job.action == Action::Move ||
                              job.action == Action::Duplicate;
        if (transfer) {
          if (job.expectedDestination.device >= 0)
            CheckDestinationDevice(job.expectedDestination.device);
          const auto expected = job.expectedSources.find(source);
          if (expected != job.expectedSources.end())
            CheckSourceDevice(expected->second.device);
        }
        Guard();
        // Do not allow volume roots, parent pseudoentries or empty paths to be
        // removed.
        std::string leaf = Leaf(source);
        if (source.empty() || source == "/" || leaf.empty() || leaf == "." ||
            leaf == "..")
          throw std::runtime_error("Refusing unsafe source path: " + source);
        struct stat sourceStat;
        if (lstat(source.c_str(), &sourceStat))
          Fail(source);
        if (job.action == Action::Link) {
          Check();
          Guard();
          auto directory = PinParent(job.destination, job.expectedDestination);
          const auto text = LinkText(job);
          const auto destination = Join(job.destination, job.entryName);
          if (symlinkat(text.c_str(), directory.Descriptor(), job.entryName.c_str()))
            Fail(destination);
          FlushPublishedName(source, destination, directory);
          Outcome(source, destination).status = "completed";
          result.completedRoots.emplace_back(source, destination);
          ++result.completed;
          if (h.fileDone)
            h.fileDone(source, destination);
          continue;
        }
        if (S_ISDIR(sourceStat.st_mode) && job.action != Action::Copy &&
            job.action != Action::Duplicate) {
          std::string parent = source.substr(0, source.find_last_of('/'));
          if (parent.empty())
            parent = "/";
          struct stat parentStat;
          if (stat(parent.c_str(), &parentStat))
            Fail(parent);
          if (sourceStat.st_dev != parentStat.st_dev)
            throw std::runtime_error(
                source +
                ": mounted volumes cannot be deleted, moved or renamed");
        }
        if (job.action == Action::Rename) {
          auto parent = PinParent(job.destinationFolder, job.expectedDestination);
          auto history = captureHistory
              ? BeginFileHistory(source, job.destination, sourceStat, parent, parent,
                                 MayTransferHistoryPin())
              : std::nullopt;
          if (history) Check();
          CommitUnusedName(source, job.destination, sourceStat, parent, true);
          FlushPublishedName(source, job.destination, parent);
          RecordFileHistory(history, sourceStat);
          Outcome(source, job.destination).status = "completed";
          result.completedRoots.emplace_back(source, job.destination);
          ++result.completed;
          if (h.fileDone)
            h.fileDone(source, job.destination);
          continue;
        }
        if (job.action == Action::Trash || job.action == Action::Restore) {
          std::string warning;
          const auto frozen = job.expectedSources.find(source);
          const NodeIdentity observed{sourceStat.st_dev, sourceStat.st_ino};
          const NodeIdentity &expected =
              frozen == job.expectedSources.end() ? observed : frozen->second;
          const auto confirmed = job.restoreTargets.find(source);
          if (!job.restoreTargets.empty() &&
              (confirmed == job.restoreTargets.end() || confirmed->second.path.empty()))
            throw std::runtime_error(source + ": original location unavailable at confirmation; retained in Trash.");
          const std::string destination =
              job.action == Action::Trash
                  ? MoveToTrash(source, &expected)
                  : RestoreFromTrash(source, &warning, &expected, confirmed == job.restoreTargets.end()
                        ? nullptr : &confirmed->second);
          auto &row = Outcome(source, destination);
          row.status = "moved";
          if (!warning.empty()) {
            row.detail = warning;
            AddError(warning);
          }
          result.completed++;
          if (h.fileDone)
            h.fileDone(source, destination);
          continue;
        }
        if (job.action == Action::Delete) {
          Snapshot deletion;
          SnapshotTree(source, deletion, sourceStat.st_dev);
          if (!SameEntry(sourceStat, deletion.at(source)))
            throw std::runtime_error(source +
                                     ": selected source changed; left untouched");
          for (const auto &entry : deletion)
            Outcome(entry.first);
          bool removedAny = false;
          try {
            RemoveCopied(source, deletion, &removedAny);
          } catch (...) {
            if (removedAny && S_ISDIR(sourceStat.st_mode))
              ++result.partialDeletions;
            throw;
          }
          result.completed++;
          continue;
        }
        std::string destination = Join(CanonicalLocalCopyPath(job.destination),
                                       named ? job.entryName : leaf);
        if (S_ISDIR(sourceStat.st_mode)) {
          const auto slash = destination.find_last_of('/');
          const auto parent = CanonicalLocalCopyPath(slash == 0 ? "/" : destination.substr(0, slash));
          const auto from = CanonicalLocalCopyPath(source);
          if (IsCopyIntoSource(parent, from))
            throw std::runtime_error(
                "Cannot copy or move a directory inside itself");
        }
        recoverableMove = job.action == Action::Move &&
                          sourceStat.st_dev != job.expectedDestination.device;
        if (recoverableMove) {
          CheckSourceDevice(sourceStat.st_dev);
          CheckDestinationDevice(job.expectedDestination.device);
          const auto &target = backingDevices.at(job.expectedDestination.device);
          fatFileMove = S_ISREG(sourceStat.st_mode) && !h.privateStaging && !job.copyForArchiveMove &&
              backingDevices.at(sourceStat.st_dev).localBfs && target.fat && !target.attributes;
          CheckTrashSource(source);
        }
        if (job.action == Action::Move && !recoverableMove &&
            !Exists(destination)) {
          MoveName(job, source, destination, sourceStat);
          selectedTransferRoots.erase(Key(sourceStat)); // Now guarded by the delivery claim.
          result.completedRoots.emplace_back(source, destination);
          ++result.completed;
          if (h.fileDone)
            h.fileDone(source, destination);
          if (h.progress)
            h.progress(source, 0);
          continue;
        }
        Snapshot beforeMove;
        if (job.action == Action::Move) {
          SnapshotTree(source, beforeMove, sourceStat.st_dev);
          CheckMoveMerges(source, destination, beforeMove);
          for (const auto &entry : beforeMove)
            Outcome(entry.first, destination + entry.first.substr(source.size()));
        }
        if (Copy(source, destination)) {
          if (copyInstead) {
            VerifyCopiedTree(source, beforeMove);
            auto &row = Outcome(source, destination);
            row.status = "source-retained";
            CopyNotice(source, "Copied without Haiku attributes by request. Original retained at its source.");
            ++result.copiedInsteadOfMoved;
            if (h.fileDone) h.fileDone(source, destination);
            continue; // Not a completed Move: do not clear cut state or retire this source.
          }
          if (job.action == Action::Move) {
            Guard();
            bool removedAny = false;
            try {
              if (recoverableMove)
                RetainMovedSource(source, beforeMove);
              else
                RemoveCopied(source, beforeMove, &removedAny);
              selectedTransferRoots.erase(Key(sourceStat));
            } catch (const Cancelled &) {
              if (!removedAny)
                result.retainedMoveCopy.emplace(source, destination);
              throw;
            }
          }
          const bool segmented = reusableJournal.AwaitingReceipt(source);
          if (segmented) {
            auto &row = Outcome(source);
            try {
              h.confirmPlannedRoot(row);
            } catch (const std::exception &error) {
              row.status = "outcome unknown";
              row.detail = error.what();
              result.copyPlanUnconfirmed = true;
              if (h.fileFailed) h.fileFailed(source, error.what());
              throw;
            }
            reusableJournal.ConfirmReceipt(source);
            if (h.fileDone) h.fileDone(source, destination);
          }
          result.completedRoots.emplace_back(source, destination);
          result.completed++;
          if (!segmented && !copyPlanId.empty()) h.confirmPlannedRoot(Outcome(source));
          if (h.fileDone)
            for (auto &entry : copied)
              h.fileDone(entry.first, entry.second.destination);
        }
      } catch (const Cancelled &) {
        if (RecordingMove() && Outcome(source).status == "unprocessed")
          Outcome(source).status = "cancelled";
        throw;
      } catch (const RemovableCopyInterrupted &e) {
        // An earlier failure already registered its scope. A frozen ID
        // alone is not evidence that its old pathname still belongs to it.
        if (!alreadySuspended)
          result.interruptedCopyFolder = e.folder.empty() ? interruptedFolder : e.folder;
        if (!alreadySuspended && !InterruptedVolumes().Contains(result.interruptedCopyFolder)) {
          for (const auto &[device, backing] : backingDevices)
            if (backing.removable && !backing.mount.empty() &&
                backing.mount == result.interruptedCopyFolder)
              InterruptedVolumes().Block(result.interruptedCopyFolder, device);
          InterruptedVolumes().Block(result.interruptedCopyFolder);
        }
        Problem(source, e.what());
        if (h.fileFailed)
          h.fileFailed(source, e.what());
        throw; // Later selected roots must not enter the disconnected mount.
      } catch (const std::runtime_error &e) {
        if (result.copyPlanUnconfirmed) throw; // No later target may be touched.
        if (job.action == Action::Copy || job.action == Action::Move ||
            job.action == Action::Duplicate) {
          try {
            CheckRemovableFailure(e);
          } catch (const RemovableCopyInterrupted &lost) {
            result.interruptedCopyFolder = lost.folder.empty() ? interruptedFolder : lost.folder;
            Problem(source, lost.what());
            if (h.fileFailed)
              h.fileFailed(source, lost.what());
            throw;
          }
        }
        Problem(source, e.what());
        AddError(e.what());
        if (h.fileFailed)
          h.fileFailed(source, e.what());
      }
    }
  }
};
// The local publisher sees a private intermediate as its source. Retain the
// original read dependencies through preflight, the conflict prompt and rename.
Hooks VirtualTransferHooks(Job &job, const Hooks &hooks) {
  const bool localCopy = job.action == Action::Copy && !IsVirtual(job.destination);
  std::set<std::string> archives;
  for (const auto &entry : job.expectedArchiveSets)
    archives.insert(entry.first);
  std::set<std::pair<dev_t, ino_t>> inputs;
  bool hasLocal = false;
  for (const auto &source : job.sources) {
    const auto from = ParseLocation(source);
    if (from.Archive())
      archives.insert(from.archive);
    if (localCopy && from.Local()) {
      struct stat st;
      if (lstat(source.c_str(), &st))
        Fail(source);
      inputs.emplace(st.st_dev, st.st_ino);
      hasLocal = true;
    }
  }
  if (hasLocal) {
    CheckTransferOutputTrees(job.sources, job.destination, hooks.proceed);
    for (const auto &[path, frozen] : job.expectedSources)
      inputs.emplace(frozen.device, frozen.inode);
  }
  for (const auto &path : archives) {
    const auto parts = FindArchiveVolumes(path);
    const auto fingerprint = parts.Fingerprint();
    if (job.expectedArchiveSets.emplace(path, fingerprint).first->second != fingerprint)
      throw std::runtime_error("Archive changed after selection. Select its entries again.");
    if (localCopy)
      for (const auto &part : parts.files)
        inputs.emplace(part.device, part.inode);
  }
  Hooks guarded = hooks;
  if (!inputs.empty()) {
    guarded.checkOverwrite = [inputs = std::move(inputs), previous = hooks.checkOverwrite](
        const std::string &path, const struct stat &target) {
      if (inputs.count({target.st_dev, target.st_ino}))
        throw std::runtime_error("Destination is a selected input or source archive volume: " + path);
      if (previous)
        previous(path, target);
    };
  }
  return guarded;
}
} // namespace
static Result RunLocal(const Job &, const Hooks &, const struct stat *, const DeferredCopy * = nullptr,
                       const PartialCopyReview * = nullptr, const ComparedReplacement * = nullptr,
                       const std::string *newFileDigest = nullptr);
Result Run(const Job &j, const Hooks &h) {
  if (j.localHistory)
    return RunFileHistory(j, h);
  if (j.action == Action::BulkRename || j.action == Action::UndoBulkRename)
    return RunBulkRename(j, h);
  if (j.action == Action::ConvertText)
    return RunTextConversion(j, h);
  if (j.action == Action::ConvertImage)
    return RunImageConversion(j, h);
  if (j.action == Action::CreateArchive || j.action == Action::ExtractArchive ||
      j.action == Action::EditArchive || j.action == Action::MoveArchive) {
    // Only creation/extraction record their outer publication. Private inner
    // operations return synchronous results, detached from the public report.
    Hooks archive = h;
    if (j.action == Action::EditArchive || j.action == Action::MoveArchive)
      archive.report.reset();
    return RunArchiveJob(j, archive);
  }
  // Source-only actions must not depend on the location in the other pane.
  const bool usesDestination =
      j.action == Action::Copy || j.action == Action::Move ||
      j.action == Action::Rename || j.action == Action::MakeDirectory ||
      j.action == Action::Duplicate || j.action == Action::Link;
  bool virtualJob = usesDestination && IsVirtual(j.destination);
  for (auto &path : j.sources)
    virtualJob = virtualJob || IsVirtual(path);
  if (virtualJob) {
    if (j.action == Action::Duplicate || j.action == Action::Link) {
      Result result;
      result.errors.push_back(
          "Guarded file clipboard transfers require local entries.");
      return result;
    }
    try {
      Job transfer = j;
      const Hooks guarded = VirtualTransferHooks(transfer, h);
      return RunVirtual(transfer, guarded);
    } catch (const Cancelled &) {
      Result result;
      result.cancelled = true;
      return result;
    } catch (const std::exception &e) {
      Result result;
      result.errors.push_back(e.what());
      return result;
    }
  }

  return RunLocal(j, h, nullptr);
}

// Synchronous, in-process only: use the regular staged copier but never
// reinterpret a compared regular file as a directory, link or replacement.
static Result RunComparedNewFile(const Job &j, const Hooks &h, const struct stat &revision,
                                 const std::string *newFileDigest) {
  if (j.action != Action::Copy || j.sources.size() != 1 || !S_ISREG(revision.st_mode)
      || j.expectedDestination.device < 0 || !j.checkDestinationWindow)
    throw std::runtime_error("Invalid comparison copy request.");
  return RunLocal(j, h, &revision, nullptr, nullptr, nullptr, newFileDigest);
}
Result RunComparedCopy(const Job &j, const Hooks &h, const struct stat &revision) {
  return RunComparedNewFile(j, h, revision, nullptr);
}
Result RunComparedSyncCopy(const Job &j, const Hooks &h, const struct stat &revision,
                           const std::string &digest) {
  if (digest.size() != 64) throw std::runtime_error("Missing comparison digest.");
  return RunComparedNewFile(j, h, revision, &digest);
}
Result RunComparedReplacement(const Job &job, const Hooks &hooks, const struct stat &source,
                              const ComparedReplacement &replacement) {
  if (job.action != Action::Copy || job.sources.size() != 1 || !job.checkDestinationWindow ||
      !job.expectedSources.count(job.sources.front()) || job.expectedDestination.device < 0 ||
      !S_ISREG(source.st_mode) || !S_ISREG(replacement.target.st_mode))
    throw std::runtime_error("Invalid comparison update request.");
  return RunLocal(job, hooks, &source, nullptr, nullptr, &replacement);
}
Result RunDeferredCopy(const Job &job, const Hooks &hooks, const DeferredCopy &plan) {
  return RunLocal(job, hooks, nullptr, &plan);
}
Result RunPartialCopy(const PartialCopyReview &review, const Hooks &hooks) {
  Job job;
  job.sources = {review.source};
  job.destination = ParentLocation(review.destination);
  job.expectedSources.emplace(review.source,
      NodeIdentity{int32_t(review.sourceIdentity.st_dev), review.sourceIdentity.st_ino});
  job.expectedDestination = {int32_t(review.parentIdentity.st_dev), review.parentIdentity.st_ino};
  return RunLocal(job, hooks, &review.sourceIdentity, nullptr, &review);
}
static Result RunLocal(const Job &j, const Hooks &h, const struct stat *revision,
                       const DeferredCopy *plan, const PartialCopyReview *partialCopy,
                       const ComparedReplacement *replacement, const std::string *newFileDigest) {
  Runner r{h, revision, plan, partialCopy, replacement, newFileDigest};
  try {
    if (j.action == Action::Move) {
      Job move = j;
      // A queued selection already carries its original identities. Guard()
      // rejects a stale entry individually without cancelling its valid siblings.
      const bool frozen = move.expectedDestination.device >= 0 &&
          std::all_of(move.sources.begin(), move.sources.end(),
                      [&](const std::string &path) { return move.expectedSources.count(path); });
      if (!frozen)
        FreezeLocalJob(move, move.destination);
      r.Execute(move);
    } else
      r.Execute(j);
  } catch (const Cancelled &) {
    r.result.cancelled = true;
  } catch (const std::exception &e) {
    r.AddError(e.what());
    if (h.report && r.pendingOutcome && h.report->OutcomeCount() == 0)
      r.Problem(r.pendingOutcome->source, e.what());
    else if (r.result.outcomes.size() == 1)
      r.Problem(r.result.outcomes.front().source, e.what());
  }
  try { r.reusableJournal.Close(); }
  catch (const std::exception &e) { r.AddError(e.what()); }
  r.FlushOutcome();
  r.SaveInterruptedRemainder(j);
  return std::move(r.result);
}
} // namespace Listi
