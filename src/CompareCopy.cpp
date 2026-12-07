// SPDX-License-Identifier: MIT
#include "FolderCompare.h"
#include "ComparedCopyJob.h"
#include "ArchiveVolumes.h"
#include "ExclusiveFileOutput.h"
#include "Sha256.h"
#include "GitHubAccount.h"
#include "GitHubEpoch.h"
#include "ManifestFiles.h"
#include "MountedVolumeScope.h"

namespace Listi {
namespace {
void CheckRoot(const ComparedFolder &root) {
  ManifestFiles::Available(root.canonical);
  struct stat st;
  if (lstat(root.path.c_str(), &st) || !S_ISDIR(st.st_mode) ||
      st.st_dev != root.device || st.st_ino != root.node ||
      ManifestFiles::Canonical(root.path) != root.canonical)
    throw std::runtime_error(root.path + ": comparison folder changed.");
}

}

bool CanUpdateComparedFile(const CompareResult &plan, size_t index) {
  if (!plan.complete || !plan.checksum || plan.projectCopies || plan.HasExclusions() ||
      plan.planScope != ComparePlanScope::Local || index >= plan.entries.size())
    return false;
  const auto &row = plan.entries[index];
  if ((row.state != CompareState::ContentDifferent && row.state != CompareState::SizeDifferent) ||
      !row.inspectionPair || !row.copyOutcome.empty() || row.leftHash.size() != 64 ||
      row.rightHash.size() != 64 || row.leftHash == row.rightHash)
    return false;
  const auto &old = plan.rightToLeft ? row.inspectionPair->leftRevision : row.inspectionPair->rightRevision;
  const auto &incoming = plan.rightToLeft ? row.inspectionPair->rightRevision : row.inspectionPair->leftRevision;
  fs_info src{}, dst{};
  return S_ISREG(incoming.st_mode) && S_ISREG(old.st_mode) &&
      old.st_nlink == 1 && old.st_uid == geteuid() &&
      !fs_stat_dev(incoming.st_dev, &src) && IsFixedLocalBfs(src) &&
      !fs_stat_dev(old.st_dev, &dst) && IsFixedLocalBfs(dst) && !(dst.flags & B_FS_IS_READONLY);
}

Result UpdateComparedFile(const CompareResult &plan, size_t index, const TransferControl &control) {
  Result refused;
  try {
    control.Check();
    ManifestFiles::Require(CanUpdateComparedFile(plan, index), "No eligible local file pair. Compare again.");
    const auto &row = plan.entries[index];
    ManifestFiles::ValidateRelative(row.relative);
    const auto source = Join(plan.Source().canonical, row.relative);
    const auto destination = Join(plan.Destination().canonical, row.relative);
    const auto &pair = *row.inspectionPair;
    const auto &incoming = plan.rightToLeft ? pair.rightRevision : pair.leftRevision;
    const auto &old = plan.rightToLeft ? pair.leftRevision : pair.rightRevision;
    const auto &srcHash = plan.rightToLeft ? row.rightHash : row.leftHash;
    const auto &dstHash = plan.rightToLeft ? row.leftHash : row.rightHash;
    const ManifestFiles::Destination sourceParent(source), targetParent(destination);
    const auto guard = [&] {
      CheckRoot(plan.Source());
      CheckRoot(plan.Destination());
      sourceParent.directory.Verify("source folder");
      targetParent.directory.Verify();
      ManifestFiles::Require(ManifestFiles::Canonical(sourceParent.parent) == sourceParent.parent &&
          ManifestFiles::Canonical(targetParent.parent) == targetParent.parent,
          "A compared file's containing folder changed. Compare again.");
      struct stat now;
      ManifestFiles::Require(!fstatat(sourceParent.directory.Descriptor(), sourceParent.leaf.c_str(),
          &now, AT_SYMLINK_NOFOLLOW) && ManifestFiles::SameRevision(now, incoming),
          "The incoming file changed since comparison. Compare again.");
    };
    guard();
    sourceParent.directory.RequireExactLeaf(sourceParent.leaf);
    targetParent.directory.RequireExactLeaf(targetParent.leaf);
    Job job{Action::Copy, {source}, targetParent.parent};
    job.expectedSources.emplace(source, NodeIdentity{int32_t(incoming.st_dev), int64_t(incoming.st_ino)});
    job.expectedDestination = {int32_t(targetParent.folder.st_dev), int64_t(targetParent.folder.st_ino)};
    job.checkDestinationWindow = guard;
    Hooks hooks;
    hooks.proceed = control.proceed;
    hooks.captureReceipt = true;
    return RunComparedReplacement(job, hooks, incoming, {old, srcHash, dstHash});
  } catch (const Cancelled &) {
    refused.cancelled = true;
  } catch (const std::exception &error) {
    refused.errors.push_back(error.what());
  }
  return refused;
}

std::string CreateComparedEmptyFolder(const CompareResult &plan, size_t index,
                                      const TransferControl &control) {
  if (!plan.complete || plan.projectCopies || plan.planScope != ComparePlanScope::Local ||
      index >= plan.entries.size())
    return "Skipped: no complete local folder plan.";
  const auto &row = plan.entries[index];
  if (row.plan != ComparePlan::CreateEmptyFolder || !row.emptyFolder)
    return "Skipped: not a verified empty folder.";
  bool created = false;
  std::string target;
  try {
    control.Check();
    const auto &leaf = row.relative;
    ManifestFiles::ValidateRelative(leaf);
    ManifestFiles::Require(leaf.find('/') == std::string::npos,
                           "Only top-level empty folders can be created.");
    const auto &pins = *row.emptyFolder;
    target = ChildLocation(plan.Destination().canonical, leaf);
    CheckRoot(plan.Source());
    CheckRoot(plan.Destination());
    pins.sourceRoot->Verify("source root");
    pins.destinationParent->Verify();
    const auto destinationFd = pins.destinationParent->Descriptor();
    struct stat current;
    if (!fstatat(destinationFd, leaf.c_str(), &current, AT_SYMLINK_NOFOLLOW))
      throw std::runtime_error("Destination already exists; it was not replaced.");
    if (errno != ENOENT)
      ManifestFiles::SystemError("Check destination");

    control.Check();
    if (!pins.sourceFolder->IsEmpty())
      throw std::runtime_error("Source folder is no longer empty.");
    // Check the source name through its pinned parent after the unfiltered scan.
    if (fstatat(pins.sourceRoot->Descriptor(), leaf.c_str(), &current, AT_SYMLINK_NOFOLLOW) ||
        !ManifestFiles::SameRevision(pins.revision, current))
      throw std::runtime_error("Source folder changed since comparison.");
    pins.destinationParent->Verify();
    if (mkdirat(destinationFd, leaf.c_str(), 0777))
      ManifestFiles::SystemError("Create empty folder");
    created = true;

    if (fstatat(destinationFd, leaf.c_str(), &current, AT_SYMLINK_NOFOLLOW))
      ManifestFiles::SystemError("Inspect new folder");
    PinnedDirectory directory(target, current.st_dev, current.st_ino);
    pins.destinationParent->RequireExactLeaf(leaf);
    FinalizeDirectory(directory, *pins.destinationParent);
    if (!directory.IsEmpty())
      throw std::runtime_error("The created folder is no longer empty.");
    return "Created empty folder: " + target;
  } catch (const Cancelled &) {
    return "Skipped: cancelled before folder creation.";
  } catch (const std::exception &error) {
    if (created)
      return "Check destination: folder creation occurred at " + target + "; " + error.what();
    return std::string("Skipped: ") + error.what();
  }
}

std::string CopyComparedFile(const CompareResult &plan, size_t index,
                             const TransferControl &control, ComparedCopyBatch *batch, bool *confirmedSync) {
  if (confirmedSync) *confirmedSync = false;
  if (!plan.CanCopy() || !plan.HasCopyPlan() || index >= plan.entries.size())
    return "Skipped: no complete copy plan.";
  const auto &row = plan.entries[index];
  if (!row.copyFile || (row.plan != ComparePlan::CopyFile && row.plan != ComparePlan::CopyAlongside))
    return "Skipped: " + (row.detail.empty() ? std::string("not a confirmed file candidate.") : row.detail);

  ComparedCopyBatch single;
  auto &created = batch ? batch->createdFolders : single.createdFolders;
  std::vector<std::string> made;
  const auto report = [&](std::string outcome) {
    if (!made.empty()) {
      outcome += "\nFolders created during this attempt (not rolled back):";
      for (const auto &folder : made)
        outcome += "\n" + folder;
    }
    return outcome;
  };
  try {
    control.Check();
    ManifestFiles::ValidateRelative(row.relative);
    const auto &file = *row.copyFile;
    const auto &src = file.revision;
    const bool zip = plan.planScope == ComparePlanScope::ZipToLocal;
    const bool ftp = plan.planScope == ComparePlanScope::FtpToLocal;
    const bool gitHub = plan.planScope == ComparePlanScope::GitHubToLocal;
    const bool download = ftp || gitHub;
    const bool remote = zip || download;
    const auto path = remote ? file.remoteEntry.path : Join(plan.Source().canonical, row.relative);
    const auto archive = zip ? ParseLocation(path).archive : std::string();
    const auto dest = ManifestFiles::Parent(Join(plan.Destination().canonical, row.relative));
    auto parents = file.destinationParents;
    const auto check = [&] {
      if (!remote)
        CheckRoot(plan.Source());
      CheckRoot(plan.Destination());
      if (!download) ManifestFiles::Available(zip ? archive : path);
      for (const auto &parent : file.sourceParents)
        parent->Verify("source directory");
      for (const auto &parent : parents)
        parent->Verify();
      struct stat current;
      if (row.plan == ComparePlan::CopyAlongside &&
          (fstatat(parents.back()->Descriptor(), Leaf(row.relative).c_str(), &current, AT_SYMLINK_NOFOLLOW) ||
           !ManifestFiles::SameRevision(file.originalTarget, current)))
        throw std::runtime_error(row.relative + ": original destination changed since comparison.");
      if (!remote && (lstat(path.c_str(), &current) || !ManifestFiles::SameRevision(src, current)))
        throw std::runtime_error(path + ": source changed since comparison.");
    };
    auto checkGitHubTree = [&] {
      control.Check();
      CheckGitHubRow(file.remoteEntry.providerIdentity);
      CheckGitHubRow(plan.gitHubTreeIdentity);
      FileEntry current;
      if (!StatFile(plan.Source().path, current, control) || !current.directory || current.link ||
          current.providerIdentity != plan.gitHubTreeIdentity)
        throw std::runtime_error("GitHub folder changed since comparison. Compare again.");
    };
    if (gitHub) checkGitHubTree();
    if (zip) {
      auto bound = control;
      bound.archiveVersion = &plan.zipVersion;
      FileEntry entry;
      bound.RequireArchiveVersion(FindArchiveVolumes(archive).Fingerprint());
      if (!StatFile(path, entry, bound) || !entry.SameRevision(file.remoteEntry))
        throw std::runtime_error(path + ": ZIP entry changed since comparison.");
    }
    made.reserve(file.missingFolders.size());
    parents.reserve(parents.size() + file.missingFolders.size());
    for (const auto &relative : file.missingFolders) {
      control.Check();
      check();
      if (zip && FindArchiveVolumes(archive).Fingerprint() != plan.zipVersion)
        throw std::runtime_error("ZIP changed since comparison.");
      auto folder = Join(plan.Destination().canonical, relative);
      ManifestFiles::Available(folder);
      const auto found = created.find(relative);
      if (found != created.end()) {
        found->second->Verify();
        parents.push_back(found->second);
        continue;
      }
      auto parent = parents.back();
      const auto leaf = Leaf(folder);
      auto make = [&] { return mkdirat(parent->Descriptor(), leaf.c_str(), 0755); };
      if (gitHub ? ClaimGitHubDownload(file.remoteEntry.providerIdentity, make) : make())
        ManifestFiles::SystemError("Create " + folder);
      made.push_back(std::move(folder));
      const auto &createdPath = made.back();
      struct stat st;
      if (fstatat(parent->Descriptor(), leaf.c_str(), &st, AT_SYMLINK_NOFOLLOW))
        ManifestFiles::SystemError("Inspect new folder " + createdPath);
      auto pin = std::make_shared<PinnedDirectory>(createdPath, st.st_dev, st.st_ino);
      parent->RequireExactLeaf(leaf);
      parents.push_back(pin);
      check();
      parent->Flush([&] { control.Check(); });
      created.emplace(relative, std::move(pin));
    }
    check();
    ManifestFiles::Available(dest);
    struct stat target;
    if (fstat(parents.back()->Descriptor(), &target))
      ManifestFiles::SystemError("Inspect " + dest);
    Job job{Action::Copy, {path}, dest};
    if (row.plan == ComparePlan::CopyAlongside)
      job.entryName = Leaf(row.OutputRelative());
    if (zip) {
      job.expectedArchiveSets.emplace(archive, plan.zipVersion);
      job.expectedRemoteSources.emplace(path, file.remoteEntry);
    } else if (!download)
      job.expectedSources.emplace(path, NodeIdentity{int32_t(src.st_dev), int64_t(src.st_ino)});
    job.expectedDestination = {int32_t(target.st_dev), int64_t(target.st_ino)};
    job.checkDestinationWindow = check;
    Hooks hooks;
    hooks.proceed = control.proceed;
    if (zip)
      hooks.checkOverwrite = [](const std::string &target, const struct stat &) {
        throw std::runtime_error(target + ": destination now exists; not replaced.");
      };
    DownloadPublisher publishGitHub;
    const auto &expectedHash = plan.rightToLeft ? row.rightHash : row.leftHash;
    if (gitHub) {
      publishGitHub = [&](const std::string &stage, const struct stat &revision) {
        checkGitHubTree();
        check(); // Recheck local ancestors after the network round trip.
        const auto &identity = file.remoteEntry.providerIdentity;
        const auto leaf = LocationLeaf(path);
        SaveExclusiveFile(parents.back()->Descriptor(), leaf, file.remoteEntry.permissions,
            [&](int fd) {
              Sha256 written;
              ReadLocalPrefix(stage, revision, revision.st_size, [&](const char *data, size_t size) {
                CheckGitHubRow(identity);
                WriteOutputBytes(fd, data, size);
                written.Update(data, size);
              }, control);
              if (written.Finish() != expectedHash)
                throw std::runtime_error("Staged download no longer matches the plan.");
              control.Check();
              CheckGitHubRow(identity);
              check();
            }, check, [&](const std::function<int()> &create) {
              control.Check();
              return ClaimGitHubDownload(identity, create);
            });
        Result done;
        done.completed = 1;
        done.outcomes.push_back({path, Join(dest, leaf), "copied", ""});
        return done;
      };
    }
    Result copied;
    if (download)
      copied = RunComparedDownload(job, hooks, file.remoteEntry,
          expectedHash, control, publishGitHub);
    else if (confirmedSync)
      copied = RunComparedSyncCopy(job, hooks, src, expectedHash);
    else
      copied = zip ? Run(job, hooks) : RunComparedCopy(job, hooks, src);
    std::string detail;
    if (!copied.outcomes.empty()) {
      const auto &out = copied.outcomes.front();
      detail = out.detail;
      if (out.status == "copied") {
        if (confirmedSync) {
          *confirmedSync = copied.completed == 1 && !copied.cancelled && copied.errors.empty();
          if (!*confirmedSync)
            return report("Check destination: copy not confirmed. " +
                          (copied.errors.empty() ? detail : copied.errors.front()));
        }
        return report("Copied: " + out.destination + (detail.empty() ? "" : " (" + detail + ")"));
      }
      if (out.status != "unprocessed" && out.status != "failed" && out.status != "skipped")
        return report("Check destination (" + out.status + "): " + detail);
    }
    if (detail.empty() && !copied.errors.empty()) detail = copied.errors.front();
    if (detail.empty()) detail = copied.cancelled ? "cancelled." : "copy not confirmed.";
    return report("Skipped: " + detail);
  } catch (const OutputNotConfirmed &error) {
    return report(std::string("Check destination: ") + error.what());
  } catch (const Cancelled &) {
    return report("Skipped: cancelled.");
  } catch (const std::exception &error) {
    return report(std::string("Skipped: ") + error.what());
  }
}
}
