// SPDX-License-Identifier: MIT
#include "CopyCheck.h"
#include "BfsCopySpace.h"
#include "DirectoryFinalization.h"
#include "DisplayPathBytes.h"
#include "Fat32CopyCheck.h"
#include "LocalCopyPaths.h"
#include "MountedVolumeScope.h"
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <stdexcept>
#include <strings.h>

namespace Listi {
namespace {
std::string CurrentDirectoryPath(const std::string &path, dev_t device, ino_t inode) {
  try {
    const auto resolved = CanonicalLocalCopyPath(path);
    struct stat entry;
    if (!lstat(resolved.c_str(), &entry) && S_ISDIR(entry.st_mode) &&
        entry.st_dev == device && entry.st_ino == inode)
      return resolved;
  } catch (const FilesystemError &) {
    // A path that could not be resolved cannot prove or disprove containment.
  }
  return {};
}
} // namespace

CopyCheckReport CheckLocalCopy(const Job &job, const std::function<void()> &checkpoint) {
  if (job.sources.empty() || job.destination.empty() || job.destination.front() != '/' ||
      job.expectedDestination.device < 0)
    throw std::runtime_error("Select local files and open a local destination folder.");
  const auto volume = job.expectedDestination.device;
  PinnedDirectory destination(job.destination, volume, job.expectedDestination.inode, true);
  CopyCheckReport report;
  size_t existing = 0, sameEntry = 0, insideSource = 0;
  size_t incompatible = 0, unchecked = 0, omitted = 0;
  std::optional<struct stat> spaceSource;
  std::optional<std::string> resolvedDestination;
  auto note = [&](const std::string &line) {
    // Bound the amount displayed and the message sent back to the window.
    if (report.details.size() + line.size() > 24000) { ++omitted; return; }
    report.details += line + "\n";
  };
  for (const auto &source : job.sources) {
    checkpoint();
    if (source.empty() || source.front() != '/')
      throw std::runtime_error("Only local selections can be checked.");
    const auto leaf = Leaf(source);
    struct stat entry;
    const auto expected = job.expectedSources.find(source);
    if (leaf.empty() || leaf == "." || leaf == ".." || expected == job.expectedSources.end() ||
        lstat(source.c_str(), &entry) || entry.st_dev != expected->second.device ||
        entry.st_ino != expected->second.inode) {
      ++unchecked;
      note(DisplayPathBytes(source) + ": selection is missing, changed or unavailable.");
      continue;
    }
    if (S_ISDIR(entry.st_mode)) {
      if (!resolvedDestination)
        resolvedDestination = CurrentDirectoryPath(job.destination, volume,
                                                   job.expectedDestination.inode);
      const auto resolvedSource = CurrentDirectoryPath(source, entry.st_dev, entry.st_ino);
      if (resolvedDestination->empty() || resolvedSource.empty()) {
        ++unchecked;
        note(DisplayPathBytes(source) + ": could not resolve whether the destination is inside this folder.");
      } else if (IsCopyIntoSource(*resolvedDestination, resolvedSource)) {
        ++insideSource;
        note(DisplayPathBytes(source) + ": cannot copy a folder into itself or one of its subfolders.");
      }
    }
    struct stat occupied;
    if (!fstatat(destination.Descriptor(), leaf.c_str(), &occupied, AT_SYMLINK_NOFOLLOW)) {
      const auto path = DisplayPathBytes(Join(job.destination, leaf));
      if (entry.st_dev == occupied.st_dev && entry.st_ino == occupied.st_ino) {
        ++sameEntry;
        note(path + ": source and destination are the same entry; cannot copy.");
      } else {
        ++existing;
        note(path + ": destination name already exists.");
      }
    } else if (errno != ENOENT) {
      const std::string reason = strerror(errno);
      ++unchecked;
      note(DisplayPathBytes(Join(job.destination, leaf)) + ": could not check name: " + reason);
    } else if (job.sources.size() == 1 && S_ISREG(entry.st_mode) && entry.st_size >= kLargeBfsCopySize) {
      spaceSource = entry;
    }
  }

  fs_info info{};
  const bool knownVolume = fs_stat_dev(volume, &info) == 0;
  if (!knownVolume) {
    report.scope = "Could not identify the destination filesystem; FAT32 rules were not checked.";
  } else if (!strcasecmp(info.fsh_name, "fat")) {
    struct stat backing;
    if (lstat(info.device_name, &backing) || !ConfirmFat32(info, {int32_t(backing.st_dev), int64_t(backing.st_ino)})) {
      report.scope = "FAT format unconfirmed; FAT32 rules were not checked.";
    } else {
      CheckFat32CopySelection(job, volume, checkpoint, [&](const auto &, const auto &,
          const char *status, const auto &detail) {
        if (!strcmp(status, "not checked")) ++unchecked;
        else ++incompatible;
        note(detail);
      });
      report.scope = "FAT32 name and size checks applied to supported entries.";
    }
  }
  std::string space;
  if (spaceSource && knownVolume && IsFixedLocalBfs(info)) {
    checkpoint();
    fs_info sourceVolume{};
    if (fs_stat_dev(spaceSource->st_dev, &sourceVolume) == 0 && IsFixedLocalBfs(sourceVolume)) {
      const auto estimate = EstimateNewBfsCopySpace(
          spaceSource->st_size, ReadStagingSpace(destination.Descriptor()));
      space = estimate.Requirement(" bytes for staging") + estimate.ReportedFree();
      if (estimate.state == BfsCopySpaceState::Unknown)
        space += " Available space could not be checked.";
      else if (estimate.state == BfsCopySpaceState::Insufficient)
        space += " Not enough space was available at the check.";
      else
        space += " The reported space was sufficient at the check.";
      space += " This estimate does not reserve space.";
    }
  }
  destination.Verify();
  report.summary = std::to_string(job.sources.size()) + " selected · " + std::to_string(existing) +
      (existing == 1 ? " existing name" : " existing names");
  if (sameEntry)
    report.summary += " · " + std::to_string(sameEntry) +
        (sameEntry == 1 ? " same entry" : " same entries");
  if (insideSource)
    report.summary += " · " + std::to_string(insideSource) +
        (insideSource == 1 ? " folder would copy inside itself" : " folders would copy inside themselves");
  if (incompatible) report.summary += " · " + std::to_string(incompatible) + " FAT32 issues";
  if (unchecked) report.summary += " · " + std::to_string(unchecked) + " not checked";
  if (!report.scope.empty()) report.scope += "\n";
  report.scope += "Existing names and same entries checked at the top level only. Write access not checked.\n";
  if (space.empty())
    report.scope += "Space not estimated. Estimates cover one regular file of at least 8 MiB "
                    "between fixed local BFS volumes, with an unused destination name.";
  else
    report.scope += space;
  if (omitted) report.details += std::to_string(omitted) + " more findings not shown.";
  return report;
}
}
