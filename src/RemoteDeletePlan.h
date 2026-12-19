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

// The share is the bound endpoint. Verify every component beneath it, even
// ancestors above the selected root. A successful case-insensitive stat is
// not evidence that the selected spelling still exists.
inline void RequireSmbSpelling(const std::string &path, TransferControl control) {
  if (ParseLocation(path).scheme != "smb") return;
  std::vector<std::string> chain;
  for (auto p = path; IsPermanentDeleteNetworkFolder(ParentLocation(p)); p = ParentLocation(p))
    chain.push_back(p);
  control.completeDeleteListing = true;
  control.listingWarning = nullptr;
  for (auto it = chain.rbegin(); it != chain.rend(); ++it) {
    const auto leaf = LocationLeaf(*it);
    if (leaf.find('\\') != std::string::npos) throw std::runtime_error(changed);
    control.smbExactChild = &leaf;
    const auto rows = ListFiles(ParentLocation(*it), control);
    size_t matches = 0;
    for (const auto &entry : rows) {
      if (entry.name != leaf) continue;
      if (entry.path != *it || entry.link || (*it != path && !entry.directory))
        throw std::runtime_error(changed);
      ++matches;
    }
    if (matches != 1)
      throw std::runtime_error("Cannot verify the exact SMB name: " + *it + ". Refresh and confirm again.");
  }
}

using Confirmed = std::map<std::string, const RemoteDeletePlan::Row *>;
inline void Collect(RemoteDeletePlan &plan, std::set<std::string> &seen, size_t root,
                    const std::string &path, const FileEntry &expected,
                    const TransferControl &control, size_t depth, const Confirmed *allowed) {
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
  plan.rows.push_back({now, root, depth});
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
    Collect(plan, seen, root, child.path, child, control, depth + 1, allowed);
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
    RequireSmbSpelling(path, control);
    Collect(*plan, seen, i, path, selected->second, control, 0, allowed);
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
struct Progress {
  size_t removed = 0;
  bool rootReported = false;
  std::string limitation;
};

inline void Execute(const Job &job, TransferControl control, Result &result,
                    const std::function<void(const std::string &, EntryOutcome)> &record,
                    const std::function<void(const std::string &)> &enter = {}) {
  if (job.action != Action::Delete || job.sources.empty())
    throw std::runtime_error("No confirmed network deletion.");
  auto plan = job.remoteDeletePlan;
  if (plan && (plan->spent.exchange(true) || plan->roots != job.sources))
    throw std::runtime_error("Deletion confirmation expired. Refresh and confirm again.");
  if (!plan && NeedsDeletePlan(job))
    throw std::runtime_error("Missing folder deletion list. Refresh and confirm again.");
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
  std::vector<Progress> progress(plan->roots.size());
  size_t next = 0;
  bool attempted = false;
  try {
    while (next < plan->rows.size()) {
      attempted = false;
      const auto &row = plan->rows[next++];
      const auto &p = row.entry.path;
      const auto &root = plan->roots[row.root];
      if (enter) enter(root);
      auto &state = progress[row.root];
      auto c = control;
      c.Check();
      std::string limitation;
      auto verifyParents = [&] {
        auto parent = p;
        for (size_t depth = row.depth; depth; --depth) {
          parent = ParentLocation(parent);
          const auto &expected = allowed.at(parent)->entry;
          FileEntry live;
          if (!StatFile(parent, live, c) || !live.directory || live.link ||
              live.providerIdentity != expected.providerIdentity)
            throw std::runtime_error(changed);
          if (limitation.empty() && live.providerIdentity.empty()) limitation = parent;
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
        if (live.providerIdentity.empty()) limitation = p;
        c.completeDeleteListing = true;
        if (!ListFiles(p, c).empty())
          throw std::runtime_error("Folder not empty. New items were left in place: " + p);
        verifyParents();
        FileEntry last;
        if (!StatFile(p, last, c) || !live.SameRevision(last))
          throw std::runtime_error(changed);
      }
      if (state.limitation.empty()) state.limitation = limitation;
      auto receipt = [&](const char *status, std::string detail) {
        if (!row.depth) {
          state.rootReported = true;
          if (state.removed && std::string(status) != "deleted") {
            ++result.partialDeletions;
            detail += " Some children were removed. Refresh before confirming again.";
          }
        }
        const auto &missing = row.depth ? limitation : state.limitation;
        if (!missing.empty()) detail += " " + DirectoryLimitation(missing);
        record(root, {p, "", status, std::move(detail)});
      };
      RequireSmbSpelling(p, c);
      auto removed = [&](const char *detail) {
        ++state.removed;
        if (!row.depth) ++result.completed;
        receipt("deleted", detail);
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
          RequireSmbSpelling(ParentLocation(p), c);
          present = StatFile(p, now, c);
          if (present) RequireSmbSpelling(p, c);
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
    if (next && !attempted) --next;
    for (; next < plan->rows.size(); ++next) {
      const auto &row = plan->rows[next];
      if (row.depth || !progress[row.root].removed)
        record(plan->roots[row.root], {row.entry.path, "", "unprocessed", "No removal requested."});
    }
    for (size_t i = 0; i < progress.size(); ++i) {
      const auto &state = progress[i];
      if (!state.removed || state.rootReported || !allowed.count(plan->roots[i]) ||
          !allowed.at(plan->roots[i])->Folder()) continue;
      ++result.partialDeletions;
      std::string detail = "Deletion stopped. Check the receipts and refresh before confirming again.";
      if (!state.limitation.empty()) detail += " " + DirectoryLimitation(state.limitation);
      record(plan->roots[i], {plan->roots[i], "", "partially deleted", detail});
    }
    throw;
  }
}
} // namespace RemoteDelete
} // namespace Listi
