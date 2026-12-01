// SPDX-License-Identifier: MIT
#include "FolderCompare.h"
#include "ComparedCopyJob.h"
#include "ManifestFiles.h"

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

std::string CopyComparedFile(const CompareResult &plan, size_t index,
                             const TransferControl &control, ComparedCopyBatch *batch) {
  if (!plan.complete || plan.planScope != ComparePlanScope::Local || index >= plan.entries.size())
    return "Skipped: no complete local comparison.";
  const auto &row = plan.entries[index];
  if (row.plan != ComparePlan::CopyFile || !row.copyFile)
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
    const auto path = Join(plan.Source().canonical, row.relative);
    const auto dest = ManifestFiles::Parent(Join(plan.Destination().canonical, row.relative));
    auto parents = file.destinationParents;
    const auto check = [&] {
      CheckRoot(plan.Source());
      CheckRoot(plan.Destination());
      ManifestFiles::Available(path);
      for (const auto &parent : file.sourceParents)
        parent->Verify("source directory");
      for (const auto &parent : parents)
        parent->Verify();
      struct stat current;
      if (lstat(path.c_str(), &current) || !ManifestFiles::SameRevision(src, current))
        throw std::runtime_error(path + ": source changed since comparison.");
    };
    made.reserve(file.missingFolders.size());
    parents.reserve(parents.size() + file.missingFolders.size());
    for (const auto &relative : file.missingFolders) {
      control.Check();
      check();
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
      if (mkdirat(parent->Descriptor(), leaf.c_str(), 0755))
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
    job.expectedSources.emplace(path, NodeIdentity{int32_t(src.st_dev), int64_t(src.st_ino)});
    job.expectedDestination = {int32_t(target.st_dev), int64_t(target.st_ino)};
    job.checkDestinationWindow = check;
    Hooks hooks;
    hooks.proceed = control.proceed;
    auto copied = RunComparedCopy(job, hooks, src);
    std::string detail;
    if (!copied.outcomes.empty()) {
      const auto &out = copied.outcomes.front();
      detail = out.detail;
      if (out.status == "copied") return report("Copied: " + out.destination +
          (detail.empty() ? "" : " (" + detail + ")"));
      if (out.status != "unprocessed" && out.status != "failed" && out.status != "skipped")
        return report("Check destination (" + out.status + "): " + detail);
    }
    if (detail.empty() && !copied.errors.empty()) detail = copied.errors.front();
    if (detail.empty()) detail = copied.cancelled ? "cancelled." : "copy not confirmed.";
    return report("Skipped: " + detail);
  } catch (const Cancelled &) {
    return report("Skipped: cancelled.");
  } catch (const std::exception &error) {
    return report(std::string("Skipped: ") + error.what());
  }
}
}
