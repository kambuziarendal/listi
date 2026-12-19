// SPDX-License-Identifier: MIT
#pragma once
#include "FileOperation.h"
#include "VirtualFile.h"
#include <algorithm>
#include <atomic>
#include <exception>
#include <set>

namespace Listi {
inline bool MatchesRemoteSelection(const FileEntry &selected, const FileEntry &current) {
  return selected.directory == current.directory && selected.link == current.link &&
         (!selected.permissionsKnown || (current.permissionsKnown && selected.permissions == current.permissions)) &&
         (!selected.sizeKnown || (current.sizeKnown && selected.size == current.size)) &&
         (!selected.modifiedKnown || selected.SameModification(current)) &&
         (selected.providerIdentity.empty() || selected.providerIdentity == current.providerIdentity);
}

inline std::string DirectoryLimitation(const std::string &path) {
  return "The server provides no stable identity for " + path +
         "; folder replacement cannot be excluded.";
}

struct RemoteDeletePlan {
  struct Row {
    FileEntry entry;
    size_t root, depth;
    // The nearest unidentified folder, or a descendant limitation on a selected root.
    std::string limitation;
    bool Folder() const { return entry.directory && !entry.link; }
  };
  std::vector<std::string> roots;
  std::vector<Row> rows;
  size_t previewBytes = 0;
  mutable std::atomic<bool> spent{false};
};

inline bool NeedsDeletePlan(const Job &job) {
  return job.action == Action::Delete &&
         std::any_of(job.expectedRemoteSources.begin(), job.expectedRemoteSources.end(),
                     [](const auto &item) { return item.second.directory && !item.second.link; });
}

namespace RemoteDelete {
inline constexpr char changed[] =
    "Folder changed during deletion. New items were not included. Refresh and confirm again.";

// SMB binds a share; SFTP binds the server root. Check every component
// below that boundary, including ancestors above the selected folder.
// A successful stat alone may have resolved a case alias.
inline void RequirePathSpelling(const std::string &path, TransferControl control,
                                bool leafLink = false) {
  const auto scheme = ParseLocation(path).scheme;
  if (scheme != "smb" && scheme != "sftp") throw std::runtime_error(changed);
  std::vector<std::string> chain;
  for (auto p = path; ParseLocation(p).path != "/";) {
    auto parent = ParentLocation(p);
    if (scheme == "smb" && ParseLocation(parent).path == "/") break;
    chain.push_back(p);
    p = std::move(parent);
  }
  control.completeDeleteListing = true;
  control.listingWarning = nullptr;
  for (auto it = chain.rbegin(); it != chain.rend(); ++it) {
    const auto leaf = LocationLeaf(*it);
    if (scheme == "smb" && leaf.find('\\') != std::string::npos) throw std::runtime_error(changed);
    control.exactDeleteChild = &leaf;
    const auto rows = ListFiles(ParentLocation(*it), control);
    size_t matches = 0;
    for (const auto &entry : rows) {
      if (entry.name != leaf) continue;
      if (entry.path != *it || entry.link != (*it == path && leafLink) ||
          (*it != path && !entry.directory))
        throw std::runtime_error(changed);
      ++matches;
    }
    if (matches != 1)
      throw std::runtime_error(std::string("Cannot verify the exact ") +
                               (scheme == "smb" ? "SMB" : "SFTP") + " name: " + *it +
                               ". Refresh and confirm again.");
  }
}

using Confirmed = std::map<std::string, const RemoteDeletePlan::Row *>;
inline void Collect(RemoteDeletePlan &plan, std::set<std::string> &seen, size_t root,
                    const std::string &path, const FileEntry &expected,
                    const TransferControl &control, size_t depth, const Confirmed *allowed,
                    std::string limitation = {}) {
  control.Check();
  if (depth > 128 || seen.size() >= 200000 || !seen.insert(path).second)
    throw std::runtime_error("Duplicate path or deletion list limit exceeded.");
  plan.previewBytes += path.size() + 2;
  if (plan.previewBytes > 4 * 1024 * 1024)
    throw std::runtime_error("Deletion preview too large. Select fewer entries.");
  if (allowed && !allowed->count(path))
    throw std::runtime_error(changed);
  FileEntry now;
  if (!StatFile(path, now, control) || !MatchesRemoteSelection(expected, now))
    throw std::runtime_error("Entry changed before deletion: " + path +
                             ". New items were not included. Refresh and confirm again.");
  if (allowed && !allowed->at(path)->entry.SameRevision(now))
    throw std::runtime_error(changed);
  now.path = path;
  if (now.directory && !now.link && now.providerIdentity.empty()) limitation = path;
  plan.rows.push_back({now, root, depth, limitation});
  if (!now.directory || now.link)
    return;
  auto children = ListFiles(path, control);
  FileEntry after;
  if (!StatFile(path, after, control) || !now.SameRevision(after))
    throw std::runtime_error(changed);
  for (const auto &child : children) {
    if (child.path != ChildLocation(path, child.name) ||
        (ParseLocation(path).scheme == "smb" && child.name.find('\\') != std::string::npos))
      throw std::runtime_error("Invalid name in deletion list.");
    Collect(plan, seen, root, child.path, child, control, depth + 1, allowed, limitation);
  }
}

inline std::shared_ptr<const RemoteDeletePlan> Read(const Job &job, TransferControl control,
                                                    const Confirmed *allowed = nullptr) {
  control.requireExactName = true;
  control.completeDeleteListing = true;
  control.listingWarning = nullptr;
  auto plan = std::make_shared<RemoteDeletePlan>();
  plan->roots = job.sources;
  std::set<std::string> seen;
  for (size_t i = 0; i < job.sources.size(); ++i) {
    const auto &path = job.sources[i];
    auto selected = job.expectedRemoteSources.find(path);
    if (selected == job.expectedRemoteSources.end() || !IsPermanentDeleteNetworkFolder(ParentLocation(path)) ||
        LocationLeaf(path).empty() || ParseLocation(path).URL() != path)
      throw std::runtime_error("No confirmed network entry. Refresh and select it again.");
    RequirePathSpelling(path, control, selected->second.link);
    const auto first = plan->rows.size();
    Collect(*plan, seen, i, path, selected->second, control, 0, allowed);
    auto &summary = plan->rows[first].limitation;
    for (size_t j = first + 1; summary.empty() && j < plan->rows.size(); ++j)
      summary = plan->rows[j].limitation;
  }
  std::sort(plan->rows.begin(), plan->rows.end(), [](const auto &a, const auto &b) {
    if (a.Folder() != b.Folder()) return !a.Folder();
    if (a.depth != b.depth) return a.depth > b.depth;
    return a.entry.path < b.entry.path;
  });
  return plan;
}
} // namespace RemoteDelete

inline std::string PrepareRemoteDelete(Job &job, TransferControl control = {}) {
  job.remoteDeletePlan.reset();
  auto plan = RemoteDelete::Read(job, control);
  std::string text = "Permanently delete these " + std::to_string(plan->rows.size()) +
      " entries? This cannot be undone. A replacement with the same name may be deleted.";
  text.reserve(text.size() + plan->previewBytes);
  for (const auto &row : plan->rows)
    text += "\n" + row.entry.path + (row.Folder() ? "/" : "");
  job.remoteDeletePlan = std::move(plan);
  return text;
}

namespace RemoteDelete {
using Recorder = std::function<void(const std::string &, EntryOutcome)>;

inline void Report(const RemoteDeletePlan &plan, const RemoteDeletePlan::Row &row,
                   const Recorder &record, const char *status, std::string detail) {
  if (!row.limitation.empty()) detail += " " + DirectoryLimitation(row.limitation);
  record(plan.roots[row.root], {row.entry.path, "", status, std::move(detail)});
}

inline void Unprocessed(const RemoteDeletePlan &plan, const RemoteDeletePlan::Row &row,
                        const Recorder &record) {
  Report(plan, row, record, "unprocessed", "No removal requested.");
}

// A queued confirmation can be cancelled or lose an endpoint before dispatch.
// Never write a second set of outcomes for an execution that already claimed it.
inline void StopBeforeStart(const Job &job, const Recorder &record) {
  const auto &plan = job.remoteDeletePlan;
  if (!plan || plan->spent.exchange(true)) return;
  for (const auto &row : plan->rows) Unprocessed(*plan, row, record);
}

inline void Execute(const Job &job, TransferControl control, Result &result,
                    const Recorder &record,
                    const std::function<void(const std::string &)> &enter = {}) {
  if (job.action != Action::Delete || job.sources.empty())
    throw std::runtime_error("No confirmed network deletion.");
  auto plan = job.remoteDeletePlan;
  if (plan && plan->spent.exchange(true))
    throw std::runtime_error("Deletion confirmation expired. Refresh and confirm again.");
  if (!plan && NeedsDeletePlan(job))
    throw std::runtime_error("Missing folder deletion list. Refresh and confirm again.");
  std::vector<size_t> removedByRoot(plan ? plan->roots.size() : job.sources.size());
  size_t next = 0;
  bool attempted = false;
  try {
    if (plan && plan->roots != job.sources)
      throw std::runtime_error("Deletion confirmation expired. Refresh and confirm again.");
    control.requireExactName = true;
    Confirmed allowed;
    if (plan)
      for (const auto &row : plan->rows)
        allowed.emplace(row.entry.path, &row);
    auto current = Read(job, control, plan ? &allowed : nullptr);
    if (!plan) {
      // Only individually selected non-folders can use the original direct confirmation.
      for (const auto &row : current->rows)
        if (row.Folder() || row.depth) throw std::runtime_error(changed);
      plan = current;
    } else {
      if (plan->rows.size() != current->rows.size()) throw std::runtime_error(changed);
      for (size_t i = 0; i < plan->rows.size(); ++i) {
        const auto &a = plan->rows[i], &b = current->rows[i];
        if (a.entry.path != b.entry.path || a.root != b.root || !a.entry.SameRevision(b.entry))
          throw std::runtime_error(changed);
      }
    }

    current.reset();
    while (next < plan->rows.size()) {
      attempted = false;
      const auto &row = plan->rows[next++];
      const auto &p = row.entry.path;
      const auto &root = plan->roots[row.root];
      if (enter) enter(root);
      auto &removedCount = removedByRoot[row.root];
      auto c = control;
      c.Check();
      auto verifyParents = [&] {
        auto parent = p;
        for (size_t depth = row.depth; depth; --depth) {
          parent = ParentLocation(parent);
          const auto &expected = allowed.at(parent)->entry;
          FileEntry live;
          if (!StatFile(parent, live, c) || !live.directory || live.link ||
              live.providerIdentity != expected.providerIdentity)
            throw std::runtime_error(changed);
        }
      };
      verifyParents();
      FileEntry live;
      if (!StatFile(p, live, c) || live.directory != row.entry.directory || live.link != row.entry.link ||
          live.providerIdentity != row.entry.providerIdentity ||
          (!row.Folder() && !row.entry.SameRevision(live)))
        throw std::runtime_error(changed);
      if (row.Folder()) {
        // Child removals change directory timestamps. Never expand the plan here.
        c.completeDeleteListing = true;
        if (!ListFiles(p, c).empty())
          throw std::runtime_error("Folder not empty. New items were left in place: " + p);
        verifyParents();
        FileEntry last;
        if (!StatFile(p, last, c) || !live.SameRevision(last))
          throw std::runtime_error(changed);
      }
      auto receipt = [&](const char *status, std::string detail) {
        if (!row.depth && removedCount) {
          ++result.partialDeletions;
          detail += " Some children were removed. Refresh before confirming again.";
        }
        Report(*plan, row, record, status, std::move(detail));
      };
      RequirePathSpelling(p, c, row.entry.link);
      auto removed = [&](const char *detail) {
        ++removedCount;
        if (!row.depth) ++result.completed;
        Report(*plan, row, record, "deleted", detail);
      };
      bool submitted = false;
      c.mutationSubmitted = &submitted;
      try {
        RemoveFile(p, row.Folder(), c);
      } catch (...) {
        auto failure = std::current_exception();
        if (!submitted) throw;
        attempted = true;
        c.mutationSubmitted = nullptr;
        FileEntry now;
        bool known = false, present = true;
        try {
          RequirePathSpelling(ParentLocation(p), c);
          present = StatFile(p, now, c);
          if (present) RequirePathSpelling(p, c, row.entry.link);
          verifyParents();
          known = true;
        } catch (...) {}
        if (known && !present) {
          removed("Removal was not acknowledged; a fresh lookup confirmed absence at this path.");
          if (!row.depth && next == plan->rows.size()) return;
        } else if (known && !live.providerIdentity.empty() && live.SameRevision(now)) {
          receipt("not deleted", "The same entry is still present.");
        } else {
          ++result.unconfirmedDeletions;
          receipt("deletion unconfirmed", "Removal was requested but not acknowledged. Inspect this path before selecting it again.");
        }
        if (row.Folder() && known && present)
          throw std::runtime_error("Folder removal failed. New items may remain: " + p);
        std::rethrow_exception(failure);
      }
      attempted = true;
      removed("Server acknowledged removal by path; replacement after the last lookup cannot be excluded.");
    }
  } catch (...) {
    if (!plan) throw;
    // A submitted request already has its own receipt. Before submission the
    // current row belongs to the untouched suffix, including failed preflight.
    if (next && !attempted) --next;
    for (; next < plan->rows.size(); ++next) {
      const auto &row = plan->rows[next];
      if (!row.depth && removedByRoot[row.root]) {
        ++result.partialDeletions;
        Report(*plan, row, record, "partially deleted",
               "Deletion stopped. Check the receipts and refresh before confirming again.");
      } else {
        Unprocessed(*plan, row, record);
      }
    }
    throw;
  }
}
} // namespace RemoteDelete
} // namespace Listi
