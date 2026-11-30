// SPDX-License-Identifier: MIT
#include "FolderCompare.h"
#include "ComparedCopyJob.h"
#include "ManifestFiles.h"

namespace Listi {
namespace {
void CheckFolder(const ComparedFolder &root, const std::string &relativeParent) {
  struct stat st;
  if (lstat(root.path.c_str(), &st) || !S_ISDIR(st.st_mode) ||
      st.st_dev != root.device || st.st_ino != root.node ||
      ManifestFiles::Canonical(root.path) != root.canonical)
    throw std::runtime_error(root.path + ": comparison folder changed.");
  const auto parent = relativeParent.empty() ? root.canonical : Join(root.canonical, relativeParent);
  if (ManifestFiles::Canonical(parent) != parent)
    throw std::runtime_error(parent + ": containing folder is now a link.");
}
}

std::string CopyComparedFile(const CompareResult &plan, size_t index, const TransferControl &control) {
  if (!plan.complete || plan.planScope != ComparePlanScope::Local || index >= plan.entries.size())
    return "Skipped: no complete local comparison.";
  const auto &row = plan.entries[index];
  if (row.plan != ComparePlan::CopyFile || !row.copyFile)
    return "Skipped: " + (row.detail.empty() ? std::string("not a confirmed file candidate.") : row.detail);
  try {
    control.Check();
    ManifestFiles::ValidateRelative(row.relative);
    const auto slash = row.relative.rfind('/');
    const auto parent = slash == std::string::npos ? "" : row.relative.substr(0, slash);
    const auto &src = row.copyFile->revision;
    const auto path = Join(plan.leftFolder.canonical, row.relative);
    const auto dest = parent.empty() ? plan.rightFolder.canonical : Join(plan.rightFolder.canonical, parent);
    Job job{Action::Copy, {path}, dest};
    job.expectedSources.emplace(path, NodeIdentity{int32_t(src.st_dev), src.st_ino});
    job.expectedDestination = {int32_t(row.copyFile->parentDevice), row.copyFile->parentNode};
    job.checkDestinationWindow = [&] {
      ManifestFiles::Available(path);
      ManifestFiles::Available(dest);
      CheckFolder(plan.leftFolder, parent);
      CheckFolder(plan.rightFolder, parent);
      struct stat current;
      if (lstat(path.c_str(), &current) || !ManifestFiles::SameRevision(src, current))
        throw std::runtime_error(path + ": source changed since comparison.");
    };
    job.checkDestinationWindow();
    Hooks hooks;
    hooks.proceed = control.proceed;
    auto copied = RunComparedCopy(job, hooks, src);
    std::string detail;
    if (!copied.outcomes.empty()) {
      const auto &out = copied.outcomes.front();
      detail = out.detail;
      if (out.status == "copied") return "Copied: " + out.destination +
          (detail.empty() ? "" : " (" + detail + ")");
      if (out.status != "unprocessed" && out.status != "failed" && out.status != "skipped")
        return "Check destination (" + out.status + "): " + detail;
    }
    if (detail.empty() && !copied.errors.empty()) detail = copied.errors.front();
    if (detail.empty()) detail = copied.cancelled ? "cancelled." : "copy not confirmed.";
    return "Skipped: " + detail;
  } catch (const Cancelled &) {
    return "Skipped: cancelled.";
  } catch (const std::exception &error) {
    return std::string("Skipped: ") + error.what();
  }
}
}
