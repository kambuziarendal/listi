// SPDX-License-Identifier: MIT
#include "CopyCheck.h"
#include "DirectoryFinalization.h"
#include "DisplayPathBytes.h"
#include "Fat32CopyCheck.h"
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <stdexcept>
#include <strings.h>

namespace Listi {
CopyCheckReport CheckLocalCopy(const Job &job, const std::function<void()> &checkpoint) {
  if (job.sources.empty() || job.destination.empty() || job.destination.front() != '/' ||
      job.expectedDestination.device < 0)
    throw std::runtime_error("Select local files and open a local destination folder.");
  const auto volume = job.expectedDestination.device;
  PinnedDirectory destination(job.destination, volume, job.expectedDestination.inode, true);
  CopyCheckReport report;
  size_t existing = 0, incompatible = 0, unchecked = 0, omitted = 0;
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
    if (!fstatat(destination.Descriptor(), leaf.c_str(), &entry, AT_SYMLINK_NOFOLLOW)) {
      ++existing;
      note(DisplayPathBytes(Join(job.destination, leaf)) + ": destination name already exists.");
    } else if (errno != ENOENT) {
      const std::string reason = strerror(errno);
      ++unchecked;
      note(DisplayPathBytes(Join(job.destination, leaf)) + ": could not check name: " + reason);
    }
  }

  fs_info info{};
  if (fs_stat_dev(volume, &info) != 0) {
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
  destination.Verify();
  report.summary = std::to_string(job.sources.size()) + " selected · " + std::to_string(existing) +
      (existing == 1 ? " existing name" : " existing names");
  if (incompatible) report.summary += " · " + std::to_string(incompatible) + " FAT32 issues";
  if (unchecked) report.summary += " · " + std::to_string(unchecked) + " not checked";
  if (!report.scope.empty()) report.scope += "\n";
  report.scope += "Existing names checked at the top level only. Free space and write access not checked.";
  if (omitted) report.details += std::to_string(omitted) + " more findings not shown.";
  return report;
}
}
