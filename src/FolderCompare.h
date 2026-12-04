// SPDX-License-Identifier: MIT
#pragma once
#include "VirtualFile.h"
#include "CompareGhosts.h"
#include <functional>
#include <map>
#include <memory>
#include <thread>
#include <string>
#include <string_view>
#include <vector>
namespace Listi {
enum class CompareState {
  OnlyLeft,
  OnlyRight,
  TypeDifferent,
  SizeDifferent,
  ContentDifferent,
  SizeMatch,
  Verified,
  DirectoryMatch,
  LinkMatch,
  Unverified,
  Error,
  PermissionsDifferent,
  ModificationTimesDifferent,
  PermissionsAndModificationTimesDifferent,
  LinkTargetDifferent,
  PotentialCaseCollision
};
enum class ComparePlan {
  None,
  CopyFile,
  CopyAlongside,
  MissingFolder,
  MissingLocalFile,
  LocalNotListed,
  KeepRight,
  KeepLeft,
  Conflict,
  UncheckedContent,
  Review,
  CreateEmptyFolder
};
enum class ComparePlanScope { NotLocal, Local, ZipToLocal, FtpToLocal, GitHubToLocal, Overlapping };
struct ComparedFolder {
  std::string path, canonical;
  dev_t device = -1;
  ino_t node = -1;
#ifdef __HAIKU__
  timespec created {};
#endif
};
class PinnedDirectory;
struct ComparedFile {
  FileEntry remoteEntry;
  struct stat revision {}, originalTarget {};
  std::vector<std::shared_ptr<const PinnedDirectory>> sourceParents, destinationParents;
  std::vector<std::string> missingFolders; // Relative to the destination comparison root.
};
struct ComparedEmptyFolder {
  struct stat revision {};
  std::shared_ptr<const PinnedDirectory> sourceRoot, sourceFolder, destinationParent;
};
struct ComparedTextPair {
  struct stat leftRevision, rightRevision;
};
struct CompareEntry {
  std::string relative, left, right, leftHash, rightHash, detail;
  CompareState state = CompareState::Error;
  int64_t leftBytes = -1, rightBytes = -1;
  ComparePlan plan = ComparePlan::None;
  std::shared_ptr<const ComparedFile> copyFile;
  std::string copyOutcome;
  std::shared_ptr<const ComparedEmptyFolder> emptyFolder;
  std::shared_ptr<const ComparedTextPair> textPair;
  bool regularFileWithMissingPeer = false; // Ordinary local inventory, regardless of content verification.
  std::string OutputRelative() const { return plan == ComparePlan::CopyAlongside ? relative + ".incoming" : relative; }
};
enum class ModificationTimeCheck { Off = -1, Exact = 0, OneSecond = 1, TwoSeconds = 2 };
struct CompareCriteria {
  bool checksum = false;
  std::string ignoreGlob, ignoreDirectoryGlob;
  bool comparePermissions = false;
  ModificationTimeCheck modificationTimes = ModificationTimeCheck::Off;
  void Validate() const;
};
struct CompareRequest {
  std::string left, right;
  bool checksum = false;
  size_t entryLimit = 100000;
  bool rightToLeft = false, collectGhosts = false, projectCopies = false;
  std::string ignoreGlob = {}, ignoreDirectoryGlob = {}; // Local name patterns.
  bool comparePermissions = false;
  ModificationTimeCheck modificationTimes = ModificationTimeCheck::Off;

  CompareCriteria Criteria() const {
    return {checksum, ignoreGlob, ignoreDirectoryGlob, comparePermissions, modificationTimes};
  }
  void SetCriteria(const CompareCriteria &criteria) {
    checksum = criteria.checksum;
    ignoreGlob = criteria.ignoreGlob;
    ignoreDirectoryGlob = criteria.ignoreDirectoryGlob;
    comparePermissions = criteria.comparePermissions;
    modificationTimes = criteria.modificationTimes;
  }
};
struct CompareResult {
  std::vector<CompareEntry> entries;
  ComparedFolder leftFolder, rightFolder;
  GhostSnapshot ghosts;
  bool rightToLeft = false, projectCopies = false;
  bool ftpRowsValidated = false; // Both visible inventories were read and rechecked.
  bool CanCopy() const { return HasCopyPlan() && (complete || ftpRowsValidated); }
  bool HasPlan() const { return HasCopyPlan() || planScope == ComparePlanScope::GitHubToLocal; }
  bool HasCopyPlan() const {
    return planScope == ComparePlanScope::Local || planScope == ComparePlanScope::ZipToLocal ||
           planScope == ComparePlanScope::FtpToLocal || (planScope == ComparePlanScope::GitHubToLocal && checksum);
  }
  const ComparedFolder &Source() const { return rightToLeft ? rightFolder : leftFolder; }
  const ComparedFolder &Destination() const { return rightToLeft ? leftFolder : rightFolder; }
  std::string gitHubTreeIdentity; // Selected folder tree ID and account generation.
  std::string ignoreGlob, ignoreDirectoryGlob;
  size_t ignored = 0, ignoredDirectories = 0; // Relative paths excluded on both sides.
  bool HasExclusions() const { return !ignoreGlob.empty() || !ignoreDirectoryGlob.empty(); }
  std::string zipVersion; // Nonempty only for a ZIP-to-local plan.
  bool complete = false, cancelled = false, checksum = false, comparePermissions = false;
  ModificationTimeCheck modificationTimes = ModificationTimeCheck::Off;
  size_t different = 0, verified = 0, sizeOnly = 0, unverified = 0;
  std::string error;
  ComparePlanScope planScope = ComparePlanScope::NotLocal;
};
struct CompareRows {
  std::vector<size_t> indices;
  size_t total = 0;
};
CompareRows SelectCompareRows(const CompareResult &, bool showMatches,
                              size_t limit);
// Used by the baseline-aware comparison worker to hash only known survivors.
using PreviouslyPairedFile = std::function<bool(const CompareResult &, std::string_view)>;
CompareResult CompareFolders(const CompareRequest &, const TransferControl & = {},
                             const PreviouslyPairedFile & = {});
bool CanInspectFirstTextDifference(const CompareResult &, size_t index);
std::string InspectFirstTextDifference(const CompareResult &, size_t index,
                                       const TransferControl & = {});
struct ComparedCopyBatch {
  std::map<std::string, std::shared_ptr<const PinnedDirectory>> createdFolders;
};
std::string CopyComparedFile(const CompareResult &, size_t index, const TransferControl &,
                             ComparedCopyBatch *batch = nullptr);
std::string CreateComparedEmptyFolder(const CompareResult &, size_t index,
                                      const TransferControl & = {});
const char *CompareLabel(CompareState);
const char *ComparePlanLabel(ComparePlan);
bool CompareMatch(CompareState);
} // namespace Listi
class BWindow;
BWindow *OpenFolderCompare(const std::string &left, const std::string &right);
using CompareThreadFactory = std::thread (*)(std::function<void()>);
BWindow *OpenFolderCompare(const std::string &left, const std::string &right,
                           CompareThreadFactory startThread);
bool FolderCompareBusy();
BWindow *OpenPanelFolderCompare(const std::string &left, const std::string &right,
                                Listi::GhostPublisher leftPane, Listi::GhostPublisher rightPane);
