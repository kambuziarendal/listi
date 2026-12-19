// SPDX-License-Identifier: MIT
// Link only VirtualLocation.cpp. Never link a filesystem or transport adapter.
#include "RemoteDeletePlan.h"
#include <cassert>
#include <iostream>

namespace Listi {
namespace {
const std::string root = "sftp://fixture/in/tree", branch = root + "/branch",
                  first = branch + "/first", other = root + "/other", late = branch + "/late";
std::map<std::string, FileEntry> entries;
std::vector<std::string> calls;
std::set<std::string> acknowledged;
std::function<void()> duringCall, beforeEntry;
std::string unreadable;
bool incomplete;
const std::string sibling = "sftp://fixture/in/sibling";
void Add(const std::string &p, bool folder = false) {
  FileEntry entry;
  entry.path = p;
  entry.name = LocationLeaf(p);
  entry.directory = folder;
  entries[p] = entry;
}
Job Ready() {
  entries.clear();
  calls.clear();
  acknowledged.clear();
  duringCall = beforeEntry = {};
  unreadable.clear();
  incomplete = false;
  Add(root, true);
  Add(branch, true);
  Add(first);
  Add(other);
  Job job{Action::Delete, {root}, ""};
  job.expectedRemoteSources[root] = entries.at(root);
  auto preview = PrepareRemoteDelete(job);
  assert(preview.find("4 entries") != std::string::npos &&
         preview.find("same name") != std::string::npos &&
         preview.find(first) != std::string::npos && preview.find(late) == std::string::npos);
  return job;
}
Result RunPlan(Job job, TransferControl control = {}) {
  Result result;
  try {
    RemoteDelete::Execute(job, control, result, [&](const std::string &source, EntryOutcome row) {
      assert(job.expectedRemoteSources.count(source));
      result.outcomes.push_back(std::move(row));
    }, [](const std::string &) { if (beforeEntry) beforeEntry(); });
  } catch (const Cancelled &) {
    result.cancelled = true;
  } catch (const std::runtime_error &e) {
    result.errors.push_back(e.what());
  }
  assert(std::find(calls.begin(), calls.end(), late) == calls.end());
  return result;
}
} // namespace

bool StatFile(const std::string &path, FileEntry &entry, const TransferControl &c, const FileEntry *) {
  c.Check();
  assert(path != late); // Never inspect a newly discovered subtree.
  if (path == unreadable) throw std::runtime_error("Lookup unavailable");
  if (!entries.count(path) || acknowledged.count(path)) return false;
  entry = entries.at(path);
  if (ParseLocation(path).scheme == "smb") {
    // As on a case-insensitive server, lookup echoes the requested spelling.
    entry.name = LocationLeaf(path);
    entry.path = path;
  }
  return true;
}
std::vector<FileEntry> ListFiles(const std::string &path, const TransferControl &c,
                                 std::vector<std::string> *, ListingMethod *) {
  c.Check();
  assert(c.completeDeleteListing);
  if (incomplete) throw std::runtime_error("Incomplete listing");
  std::vector<FileEntry> result;
  for (const auto &[p, entry] : entries)
    if (ParentLocation(p) == path && !acknowledged.count(p) &&
        (!c.smbExactChild || entry.name == *c.smbExactChild))
      result.push_back(entry);
  return result;
}
void RemoveFile(const std::string &path, bool directory, const TransferControl &c) {
  c.Check();
  *c.mutationSubmitted = true;
  calls.push_back(path);
  if (duringCall) duringCall();
  assert(directory == entries.at(path).directory);
  if (directory && !ListFiles(path, c).empty()) throw std::runtime_error("Not empty");
  acknowledged.insert(path);
}
} // namespace Listi

int main() {
  using namespace Listi;
  for (bool filled : {false, true}) {
    for (bool unknown : {false, true}) {
      auto plan = Ready();
      if (!filled) {
        entries.clear();
        Add(root, true);
        PrepareRemoteDelete(plan);
      }
      duringCall = [unknown] {
        if (calls.back() != root) return;
        acknowledged.insert(root);
        if (unknown) unreadable = root;
        throw std::runtime_error("Last rmdir reply lost");
      };
      const auto result = RunPlan(plan);
      assert(result.completed == int(!unknown) && result.unconfirmedDeletions == int(unknown));
      assert(result.partialDeletions == int(unknown && filled));
      assert(result.errors.size() == size_t(unknown));
      assert(result.outcomes.size() == calls.size() && calls.size() == (filled ? 4u : 1u));
      assert(result.outcomes.back().source == root &&
             result.outcomes.back().status == (unknown ? "deletion unconfirmed" : "deleted"));
      assert(std::count(calls.begin(), calls.end(), root) == 1);
      assert(!RunPlan(plan).errors.empty() && std::count(calls.begin(), calls.end(), root) == 1);
    }
  }

  const std::string parent = "smb://fixture/share/foo", selected = parent + "/foo",
                    file = selected + "/foo";
  for (const auto &renamed : {file, selected, parent, std::string{}}) {
    Ready();
    entries.clear();
    Add(parent, true);
    Add(selected, true);
    Add(file);
    Job smb{Action::Delete, {selected}, ""};
    smb.expectedRemoteSources[selected] = entries.at(selected);
    PrepareRemoteDelete(smb);
    beforeEntry = [&] {
      if (renamed.empty()) return;
      auto &e = entries.at(renamed);
      e.name = "FOO";
      e.path = ParentLocation(renamed) + "/FOO";
    };
    const auto result = RunPlan(smb);
    if (renamed.empty()) {
      assert(result.completed == 1 && (calls == std::vector<std::string>{file, selected}));
    } else {
      assert(!result.completed && calls.empty() && result.errors.size() == 1 &&
             result.errors.front().find("exact SMB name") != std::string::npos);
    }
  }
  Ready();
  entries.clear();
  Add(parent, true);
  Add(selected, true);
  Job empty{Action::Delete, {selected}, ""};
  empty.expectedRemoteSources[selected] = entries.at(selected);
  PrepareRemoteDelete(empty);
  beforeEntry = [&] { entries.at(selected).name = "FOO"; };
  assert(!RunPlan(empty).errors.empty() && calls.empty());

  auto job = Ready();
  auto queued = job;
  auto r = RunPlan(queued);
  assert(r.completed == 1 && r.errors.empty() && r.outcomes.size() == 4 &&
         (calls == std::vector<std::string>{first, other, branch, root}));
  assert(!RunPlan(job).errors.empty() && calls.size() == 4);

  job = Ready();
  job.sources = {other};
  assert(!RunPlan(job).errors.empty() && calls.empty());
  job = Ready();
  duringCall = [] { throw std::runtime_error("Lost reply"); };
  r = RunPlan(job);
  assert(r.unconfirmedDeletions == 1 && !r.completed && calls.size() == 1 &&
         r.outcomes.front().status == "deletion unconfirmed" &&
         r.outcomes[1].status == "unprocessed");
  job = Ready();
  duringCall = [] {
    acknowledged.insert(first);
    throw std::runtime_error("Lost reply after acknowledgement");
  };
  r = RunPlan(job);
  assert(!r.unconfirmedDeletions && r.partialDeletions == 1 && calls.size() == 1 &&
         r.outcomes.front().status == "deleted");
  job = Ready();
  Add(late);
  assert(!RunPlan(job).errors.empty() && calls.empty());
  job = Ready();
  job.remoteDeletePlan.reset();
  assert(!RunPlan(job).errors.empty() && calls.empty());
  job = Ready();
  incomplete = true;
  assert(!RunPlan(job).errors.empty() && calls.empty());
  try {
    PrepareRemoteDelete(job);
    assert(false);
  } catch (const std::runtime_error &) {
    assert(!job.remoteDeletePlan && calls.empty());
  }
  job = Ready();
  Add(late, true);
  assert(!RunPlan(job).errors.empty() && calls.empty());
  job = Ready();
  entries.at(branch).providerIdentity = "known";
  PrepareRemoteDelete(job);
  entries.at(branch).providerIdentity.clear();
  assert(!RunPlan(job).errors.empty() && calls.empty());
  job = Ready();
  entries.at(root).providerIdentity = "root";
  entries.at(branch).providerIdentity = "branch";
  job.expectedRemoteSources[root] = entries.at(root);
  PrepareRemoteDelete(job);
  r = RunPlan(job);
  assert(r.completed == 1 && r.outcomes.front().detail.find("no stable identity") == std::string::npos);
  job = Ready();
  Add(sibling, true);
  Add(sibling + "/file");
  job.sources.push_back(sibling);
  job.expectedRemoteSources[sibling] = entries.at(sibling);
  PrepareRemoteDelete(job);
  r = RunPlan(job);
  assert(r.completed == 2 && calls.size() == 6 && calls[3] == branch);
  job = Ready();
  entries.at(branch).link = true;
  assert(!RunPlan(job).errors.empty() && calls.empty());

  job = Ready();
  duringCall = [] { if (calls.size() == 1) Add(late); };
  r = RunPlan(job);
  assert(r.partialDeletions == 1 && !r.completed && calls.size() == 2 &&
         r.errors.at(0).find("New items") != std::string::npos &&
         r.outcomes.back().status == "partially deleted");
  assert(!RunPlan(job).errors.empty() && calls.size() == 2);

  job = Ready();
  duringCall = [] { if (calls.back() == branch) Add(late); };
  r = RunPlan(job);
  assert(r.unconfirmedDeletions == 1 && r.partialDeletions == 1 && !r.completed &&
         calls.size() == 3 && !acknowledged.count(branch));

  job = Ready();
  duringCall = [] { acknowledged.insert(other); }; // Disappeared independently.
  r = RunPlan(job);
  assert(calls.size() == 1 && r.partialDeletions == 1 && !r.completed);

  job = Ready();
  TransferControl stop;
  stop.proceed = [] { return calls.empty(); };
  r = RunPlan(job, stop);
  assert(r.cancelled && r.partialDeletions == 1 && calls.size() == 1);
  assert(!RunPlan(job).errors.empty() && calls.size() == 1);

  job = Ready();
  Add(first); // Same name, no identity and indistinguishable metadata.
  r = RunPlan(job);
  assert(r.completed && r.outcomes.front().detail.find("no stable identity") != std::string::npos);
  job = Ready();
  entries.at(root).directory = false;
  Job single{Action::Delete, {root}, ""};
  single.expectedRemoteSources[root] = entries.at(root);
  assert(RunPlan(single).completed == 1 && calls == std::vector<std::string>{root});
  std::cout << "PASS confirmed remote deletion: preview, order, changes, cancellation, replay, receipts and identity limit\n";
}
