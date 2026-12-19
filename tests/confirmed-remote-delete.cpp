// SPDX-License-Identifier: MIT
// Never link a filesystem or transport adapter. Keep the report database in memory.
#include "RemoteDeletePlan.h"
#include "JobReportStore.h"
#include <sqlite3.h>
#include <cassert>
#include <iostream>

extern "C" int __real_sqlite3_open_v2(const char *, sqlite3 **, int, const char *);
extern "C" int __wrap_sqlite3_open_v2(const char *path, sqlite3 **db, int flags, const char *vfs) {
  assert(path && !*path);
  return __real_sqlite3_open_v2(":memory:", db, flags | SQLITE_OPEN_MEMORY, vfs);
}

namespace Listi {
namespace {
const std::string root = "sftp://fixture/in/tree", branch = root + "/branch",
                  first = branch + "/first", other = root + "/other", late = branch + "/late";
std::map<std::string, FileEntry> entries;
std::vector<std::string> calls;
std::set<std::string> acknowledged;
std::function<void()> duringCall, beforeEntry;
std::string unreadable, deniedListing;
bool incomplete, duplicate;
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
  deniedListing.clear();
  incomplete = duplicate = false;
  Add(ParentLocation(root), true);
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
Result RunPlan(Job job, TransferControl control = {}, bool beforeStart = false) {
  Result result;
  auto store = JobReportStore::ForJob(job, false);
  const bool claimed = job.remoteDeletePlan && !job.remoteDeletePlan->spent.load();
  auto record = [&](const std::string &source, EntryOutcome row) {
    assert(job.expectedRemoteSources.count(source));
    store->WriteOutcome(row, false, source);
  };
  try {
    if (beforeStart) RemoteDelete::StopBeforeStart(job, record);
    else RemoteDelete::Execute(job, control, result, record,
                               [](const std::string &) { if (beforeEntry) beforeEntry(); });
  } catch (const Cancelled &) {
    result.cancelled = true;
  } catch (const std::runtime_error &e) {
    result.errors.push_back(e.what());
  }
  if (job.remoteDeletePlan) assert(job.remoteDeletePlan->spent.load());
  const auto count = store->OutcomeCount();
  RemoteDelete::StopBeforeStart(job, record);
  assert(store->OutcomeCount() == count);
  for (const auto &error : result.errors) store->AddError(error);
  store->Seal();
  std::set<std::string> names;
  for (size_t start = 0; start < count + result.errors.size(); start += 2) {
    auto page = store->Page(start, 2);
    assert(!page.incomplete && page.total == count + result.errors.size());
    for (auto &row : page.outcomes) {
      assert(names.insert(row.source).second);
      result.outcomes.push_back(std::move(row));
    }
  }
  assert(!store->Incomplete() && names.size() == count);
  if (claimed) {
    assert(count == job.remoteDeletePlan->rows.size());
    for (const auto &row : job.remoteDeletePlan->rows) assert(names.count(row.entry.path));
  } else if (job.remoteDeletePlan) {
    assert(!count); // Replaying a consumed plan cannot emit another receipt.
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
  if (IsVirtual(path)) {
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
  if (path == deniedListing) throw std::runtime_error("Cannot list parent");
  if (incomplete) throw std::runtime_error("Incomplete listing");
  std::vector<FileEntry> result;
  for (const auto &[p, entry] : entries)
    if (ParentLocation(p) == path && !acknowledged.count(p) &&
        (!c.exactDeleteChild || entry.name == *c.exactDeleteChild))
      result.push_back(entry);
  if (duplicate && !result.empty()) result.push_back(result.front());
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
  auto untouched = [](const Result &result, size_t count) {
    assert(!result.completed && !result.partialDeletions && !result.unconfirmedDeletions);
    assert(calls.empty() && result.outcomes.size() == count);
    for (const auto &row : result.outcomes)
      assert(row.status == "unprocessed" && row.detail.find("no stable identity") != std::string::npos);
  };
  for (int mode = 0; mode < 5; ++mode) {
    auto plan = Ready();
    TransferControl check;
    int probes = 0;
    if (mode == 0) Add(late);
    if (mode == 1) duplicate = true;
    if (mode == 2) check.proceed = [&] { return ++probes < 4; };
    if (mode == 3) incomplete = true;
    const auto stopped = RunPlan(plan, check, mode == 4);
    untouched(stopped, 4);
    assert(stopped.cancelled == (mode == 2));
    assert(stopped.errors.size() == size_t(mode != 2 && mode != 4));
    assert(RunPlan(plan).outcomes.empty() && calls.empty());
  }
  {
    auto plan = Ready();
    entries.at(first).providerIdentity = "file-id";
    PrepareRemoteDelete(plan);
    duringCall = [] { throw std::runtime_error("Refused"); };
    const auto rejected = RunPlan(plan);
    assert(calls.size() == 1 && rejected.outcomes.front().status == "not deleted");
    const auto &summary = rejected.outcomes.back();
    assert(summary.source == root && summary.status == "unprocessed" &&
           summary.detail.find("no stable identity for " + root + ";") != std::string::npos);
  }
  for (bool partial : {false, true}) {
    auto plan = Ready();
    entries.at(root).providerIdentity = "stable";
    plan.expectedRemoteSources[root] = entries.at(root);
    PrepareRemoteDelete(plan);
    if (!partial) Add(late);
    TransferControl stop;
    stop.proceed = [] { return calls.empty(); };
    const auto result = RunPlan(plan, stop);
    assert(result.outcomes.size() == 4 && result.cancelled == partial &&
           result.partialDeletions == int(partial) && calls.size() == size_t(partial));
    for (const auto &row : result.outcomes) {
      const bool limited = row.detail.find("no stable identity for " + branch + ";") != std::string::npos;
      assert(limited == (row.source != other));
      assert(row.status == (partial && row.source == first ? "deleted" :
                            partial && row.source == root ? "partially deleted" : "unprocessed"));
    }
  }
  for (bool filled : {false, true}) {
    for (bool unknown : {false, true}) {
      auto plan = Ready();
      if (!filled) {
        entries.clear();
        Add(ParentLocation(root), true);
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

  // Directory records expose the real spelling; stat still resolves the old URL.
  enum class Change { None, BeforeCheck, AfterCheck, Denied, DeniedAfterCheck, AfterFirst };
  for (auto change : {Change::None, Change::BeforeCheck, Change::AfterCheck,
                      Change::Denied, Change::DeniedAfterCheck, Change::AfterFirst}) {
    Ready();
    entries.clear();
    const std::string ancestor = "sftp://fixture/Foo", tree = ancestor + "/tree";
    const auto file = tree + "/item";
    Add(ancestor, true);
    Add(tree, true);
    Add(file);
    Job plan{Action::Delete, {tree}, ""};
    plan.expectedRemoteSources[tree] = entries.at(tree);
    PrepareRemoteDelete(plan);
    auto renameParent = [&] {
      entries.at(ancestor).name = "FOO";
      entries.at(ancestor).path = "sftp://fixture/FOO";
    };
    if (change == Change::BeforeCheck) renameParent();
    if (change == Change::AfterCheck) beforeEntry = renameParent;
    if (change == Change::Denied) deniedListing = ParentLocation(ancestor);
    if (change == Change::DeniedAfterCheck)
      beforeEntry = [&] { deniedListing = ParentLocation(ancestor); };
    if (change == Change::AfterFirst) duringCall = renameParent;
    const auto result = RunPlan(plan);
    if (change == Change::None) {
      assert(result.completed == 1 && (calls == std::vector<std::string>{file, tree}));
    } else if (change == Change::AfterFirst) {
      assert(calls == std::vector<std::string>{file} && result.partialDeletions == 1 &&
             result.outcomes.front().status == "deleted" &&
             result.outcomes.back().status == "partially deleted");
    } else {
      untouched(result, 2);
      assert(result.errors.size() == 1);
      const bool denied = change == Change::Denied || change == Change::DeniedAfterCheck;
      assert(result.errors.front().find(denied ? "Cannot list parent" : "exact SFTP name") != std::string::npos);
    }
  }

  {
    Ready();
    entries.clear();
    const std::string top = "sftp://fixture/Foo";
    Add(top, true);
    Job direct{Action::Delete, {top}, ""};
    direct.expectedRemoteSources[top] = entries.at(top);
    PrepareRemoteDelete(direct);
    beforeEntry = [&] { entries.at(top).name = "FOO"; };
    untouched(RunPlan(direct), 1);
    entries.at(top).name = "Foo";
    beforeEntry = {};
    PrepareRemoteDelete(direct);
    assert(RunPlan(direct).completed == 1 && calls == std::vector<std::string>{top});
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
  entries.at(selected).name = "FOO";
  const auto missing = RunPlan(empty);
  untouched(missing, 1);
  assert(!missing.errors.empty());
  entries.at(selected).name = "foo";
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
  std::cout << "PASS confirmed remote deletion: SFTP/SMB path spelling, JobReportStore pages, early stops, unique receipts, preview, order, changes, cancellation, replay, receipts and identity limit\n";
}
