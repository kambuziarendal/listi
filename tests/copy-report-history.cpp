// SPDX-License-Identifier: MIT
#include "CopyReportHistory.h"
#include "ComparedCopyJob.h"
#include "FileRevisionKey.h"
#include "RecoveryInventory.h"
#include "MessageStore.h"
#include <FindDirectory.h>
#include <Path.h>
#include <algorithm>
#include <cassert>
#include <csignal>
#include <sys/wait.h>
#include <sqlite3.h>
#include <filesystem>
#include <fstream>
#include <fcntl.h>
#include <unistd.h>

using namespace Listi;
namespace fs = std::filesystem;

static void TestInterruptedSelection(const fs::path &base) {
  const auto src = base / "inputs", dst = base / "outputs";
  fs::create_directories(src);
  fs::create_directories(dst / "B"); // Definite type conflict before publication.
  Job copy{Action::Copy, {}, dst.string()};
  for (char c : std::string("ABCDEF")) {
    auto path = src / std::string(1, c);
    std::ofstream(path) << std::string(4096, c);
    copy.sources.push_back(path.string());
  }
  struct stat folder;
  assert(lstat(dst.c_str(), &folder) == 0);
  copy.expectedDestination = {int32_t(folder.st_dev), int64_t(folder.st_ino)};
  bool proceed = true;
  Hooks hooks;
  hooks.report = JobReportStore::ForJob(copy, true);
  hooks.captureReceipt = true;
  hooks.proceed = [&] { return proceed; };
  hooks.fileFailed = [&](const std::string &path, const std::string &) {
    assert(path == (src / "B").string());
    proceed = false;
  };
  const auto stopped = Run(copy, hooks);
  assert(stopped.cancelled && stopped.completed == 1);
  assert(hooks.report->HasCopyRemainder());
  const auto db = base / "interrupted.sqlite";
  std::ofstream(db).close();
  hooks.report->SaveSnapshot(db, "Interrupted local copy", "");
  hooks.report.reset();
  fs::remove(dst / "B");
  std::ofstream(src / "changed") << std::string(4096, 'X');
  fs::rename(src / "changed", src / "C");
  std::ofstream(dst / "D") << "unrelated";

  std::string title, summary;
  auto saved = JobReportStore::OpenSnapshot(db, title, summary);
  auto preview = ReviewCopyRemainder(*saved);
  assert(preview.eligible.size() == 3);
  assert(preview.description.find("1 previous deliveries unchanged") != std::string::npos);
  assert(preview.description.find("Source changed") != std::string::npos);
  assert(preview.description.find("Destination exists") != std::string::npos);
  std::ofstream(dst / "E") << "late";
  bool refused = false;
  try { PrepareCopyRemainder(preview.eligible); }
  catch (const std::runtime_error &) { refused = true; }
  assert(refused && !fs::exists(dst / "B"));
  fs::remove(dst / "E");
  auto resumed = PrepareCopyRemainder(ReviewCopyRemainder(*saved).eligible);
  assert((resumed.sources == std::vector<std::string>{(src / "B").string(), (src / "E").string(),
                                                      (src / "F").string()}));
  std::ofstream(dst / "F") << "arrived after queueing";
  const auto done = Run(resumed, {});
  assert(done.completed == 2 && done.errors.size() == 1);
  const auto read = [](const fs::path &p) {
    std::ifstream in(p, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(in), {});
  };
  for (char c : std::string("ABE")) assert(read(dst / std::string(1, c)) == std::string(4096, c));
  assert(read(dst / "D") == "unrelated" && read(dst / "F") == "arrived after queueing");
  assert(!fs::exists(dst / "C"));
  assert(ReviewCopyRemainder(*saved).eligible.empty());
  std::ofstream(dst / "A") << "edited delivery";
  assert(ReviewCopyRemainder(*saved).description.find("Previous delivery cannot be verified") != std::string::npos);
  puts("PASS interrupted local copy reopened: grouped remaining files, unchanged delivery not replayed, stale inputs and occupied outputs excluded");
}

static std::string JournalMode(sqlite3 *db, const char *pragma) {
  sqlite3_stmt *query = nullptr;
  assert(sqlite3_prepare_v2(db, pragma, -1, &query, nullptr) == SQLITE_OK);
  assert(sqlite3_step(query) == SQLITE_ROW);
  const std::string mode(reinterpret_cast<const char *>(sqlite3_column_text(query, 0)));
  assert(sqlite3_finalize(query) == SQLITE_OK);
  return mode;
}

static void TestCrashPlan(const fs::path &base, bool legacyRollback) {
  fs::create_directory(base);
  const auto source = base / "plan-source", target = base / "plan-target";
  fs::create_directory(source);
  fs::create_directory(target);
  Job job{Action::Copy, {}, target.string()};
  std::map<std::string, std::string> revisions;
  struct stat observed;
  assert(lstat(target.c_str(), &observed) == 0);
  job.expectedDestination = {int32_t(observed.st_dev), int64_t(observed.st_ino)};
  for (const auto name : {"A", "B", "C", "D"}) {
    auto path = source / name;
    job.sources.push_back(path.string());
    std::ofstream(path) << name;
    assert(lstat(path.c_str(), &observed) == 0);
    revisions.emplace(path.string(), FileRevisionKey(observed));
  }

  // The native runner lazily allocates a private settings directory. Both
  // sides of the fork must observe the same directory and lock file.
  (void)SavedCopyReports();
  int boundary[2];
  assert(pipe(boundary) == 0);
  const auto child = fork();
  assert(child >= 0);
  if (child == 0) {
    close(boundary[0]);
    CopyPlanJournal journal;
    assert(!journal.Start(job, revisions).empty());
    journal.Begin(job.sources[0]);
    std::ofstream(target / "A") << "A";
    assert(lstat((target / "A").c_str(), &observed) == 0);
    journal.Confirm({job.sources[0], (target / "A").string(), "copied", "", {}, "",
                     FileRevisionKey(observed)});
    journal.Begin(job.sources[1]);
    // The final name exists, but the writer dies before its confirmation record.
    std::ofstream(target / "B") << "B";
    const auto path = journal.DirectoryPath() + "/plan.sqlite";
    // Legacy plans have a hot rollback journal. For a current plan keep the
    // writer open: committed transitions must survive in its WAL, and spilled
    // but uncommitted confirmation frames must never be treated as delivered.
    if (legacyRollback) journal.CloseWriter();
    sqlite3 *db = nullptr;
    assert(sqlite3_open_v2(path.c_str(), &db, SQLITE_OPEN_READWRITE, nullptr) == SQLITE_OK);
    const auto mode = JournalMode(db, legacyRollback ? "PRAGMA journal_mode=DELETE" : "PRAGMA journal_mode");
    if (legacyRollback) assert(mode == "delete");
    assert(sqlite3_exec(db, "BEGIN IMMEDIATE; UPDATE entries SET status='copied' WHERE id=2;",
                       nullptr, nullptr, nullptr) == SQLITE_OK);
    assert(sqlite3_db_cacheflush(db) == SQLITE_OK);
    assert(fs::file_size(path + (mode == "wal" ? "-wal" : "-journal")) > 0);
    assert(write(boundary[1], path.data(), path.size()) == ssize_t(path.size()));
    close(boundary[1]);
    for (;;) pause();
  }

  close(boundary[1]);
  std::string path;
  char chunk[256];
  ssize_t length;
  while ((length = read(boundary[0], chunk, sizeof(chunk))) > 0)
    path.append(chunk, length);
  close(boundary[0]);
  const auto active = SavedCopyReports();
  const bool writerHidden = std::find(active.begin(), active.end(), path) == active.end();
  assert(kill(child, SIGKILL) == 0);
  int status;
  assert(waitpid(child, &status, 0) == child && WIFSIGNALED(status) && WTERMSIG(status) == SIGKILL);
  assert(writerHidden && length == 0 && !path.empty());
  const auto saved = SavedCopyReports();
  assert(std::find(saved.begin(), saved.end(), path) != saved.end());
  const auto folder = fs::path(path).parent_path();
  assert(!fs::exists(folder / "report.sqlite"));

  std::string title, summary;
  const bool wal = fs::exists(path + "-wal");
  assert(!legacyRollback || !wal);
  assert(fs::file_size(path + (wal ? "-wal" : "-journal")) > 0);
  auto plan = JobReportStore::OpenSnapshot(path, title, summary, 1);
  assert(!fs::exists(path + "-journal"));
  const auto receipt = plan->Page(0, 4);
  assert(!receipt.incomplete && receipt.total == 4 && receipt.outcomes.size() == 4);
  assert(receipt.outcomes[0].status == "copied");
  assert(receipt.outcomes[1].status == "outcome unknown");
  assert(receipt.outcomes[2].status == "unprocessed");
  assert(receipt.outcomes[3].status == "unprocessed");
  // An uncertain entry has no authority even if its name is empty again.
  fs::rename(target / "B", target / "B-inspected");
  std::ofstream(source / "C", std::ios::app) << "changed";
  auto preview = ReviewCopyRemainder(*plan);
  assert(preview.eligible.size() == 1 && preview.eligible[0].source == job.sources[3]);
  assert(preview.description.find("1 previous deliveries unchanged") != std::string::npos);
  assert(preview.description.find("Outcome unknown") != std::string::npos);
  assert(preview.description.find("Source changed") != std::string::npos);
  assert(!fs::exists(target / "B") && !fs::exists(target / "D"));
  assert(Run(PrepareCopyRemainder(preview.eligible), {}).completed == 1);
  const auto read = [](const fs::path &entry) {
    std::ifstream data(entry);
    return std::string(std::istreambuf_iterator<char>(data), {});
  };
  assert(read(target / "A") == "A" && read(target / "B-inspected") == "B");
  assert(!fs::exists(target / "B") && !fs::exists(target / "C") && read(target / "D") == "D");
  plan.reset();
  assert(!fs::exists(path + "-wal") && !fs::exists(path + "-shm"));
  fs::remove_all(folder);
  printf("PASS %s crash: dead writer exposes original plan, blocks uncertain and stale rows, resumes only the untouched row\n",
         wal ? "WAL" : "rollback");
}

static fs::path FindOwnedSegment(const fs::path &target, const std::string &id) {
  BPath settings;
  assert(find_directory(B_USER_SETTINGS_DIRECTORY, &settings) == B_OK);
  const auto inventory = fs::path(settings.Path()) / "Listi-recovery";
  fs::path match;
  for (const auto &entry : fs::directory_iterator(inventory)) {
    if (!fs::is_regular_file(entry.symlink_status())) continue;
    BMessage anchor;
    try { anchor = LoadMessageStore(entry.path(), true); }
    catch (const std::runtime_error &) { continue; }
    if ((anchor.GetInt32("copy_segment", 0) == 1 ||
         anchor.GetInt32("fixed_copy_segment", 0) == 1 ||
         anchor.GetInt32("moving_copy_segment", 0) == 1) && id == anchor.GetString("copy_plan_id", "") &&
        target == fs::path(anchor.GetString("path", "")).parent_path()) {
      assert(match.empty());
      match = entry.path();
    }
  }
  assert(!match.empty());
  return match;
}

static void TestMissingSegmentReceipt() {
  // This path must be fixed BFS even when the audit binaries are on a RAM disk.
  auto pattern = (fs::path(getenv("HOME")) / "Listi-receipt-XXXXXX").string();
  assert(mkdtemp(pattern.data()));
  const fs::path root(pattern), target = root / "target";
  fs::create_directory(target);
  Job copy{Action::Copy, {}, target.string()};
  struct stat st;
  assert(!lstat(target.c_str(), &st));
  copy.expectedDestination = {int32_t(st.st_dev), int64_t(st.st_ino)};
  for (auto name : {"A", "B"}) {
    auto src = root / name;
    std::ofstream(src) << name;
    copy.sources.push_back(src.string());
  }
  std::string id, planDir;
  {
    CopyPlanJournal journal;
    Hooks hooks;
    hooks.report = JobReportStore::ForJob(copy, true);
    hooks.captureReceipt = true;
    hooks.saveCopyPlan = [&](const auto &revisions) {
      id = journal.Start(copy, revisions);
      planDir = journal.DirectoryPath();
      return id;
    };
    hooks.beginPlannedRoot = [&](const std::string &src) {
      assert(src == copy.sources[0]);
      journal.Begin(src);
    };
    hooks.confirmPlannedRoot = [&](EntryOutcome row) {
      assert(row.source == copy.sources[0] && row.status == "copied");
      row.source += "-missing"; // Real SQLite refuses a nonexistent plan row.
      journal.Confirm(row);
    };
    int done = 0;
    hooks.fileDone = [&](const auto &, const auto &) { ++done; };
    const auto result = Run(copy, hooks);
    assert(result.copyPlanUnconfirmed && done == 0 && result.completed == 0 && result.completedRoots.empty());
    assert(hooks.report->FindOutcome(copy.sources[0]).status == "outcome unknown");
    assert(hooks.report->ErrorCount() && fs::exists(target / "A") && !fs::exists(target / "B"));
  }
  std::string title, summary;
  auto plan = JobReportStore::OpenSnapshot(planDir + "/plan.sqlite", title, summary, 1);
  const auto page = plan->Page(0, 2);
  assert(page.outcomes.size() == 2 && page.outcomes[0].status == "outcome unknown" &&
         page.outcomes[1].status == "unprocessed");
  plan.reset();
  fs::remove_all(planDir);
  // Even without the plan/report the inventory describes this exact target.
  const auto review = ReviewRecovery("", RecoveryReview::JournalOnly);
  assert(review.find("consult the copy plan for the delivery receipt") != std::string::npos &&
         review.find(copy.sources[0]) != std::string::npos && review.find((target / "A").string()) != std::string::npos);
  assert(fs::remove(FindOwnedSegment(target, id)));
  fs::remove_all(root);
  puts("PASS unconfirmed segment receipt retains independent evidence, stops next file and sends no success");
}

static void TestOccupiedSegmentStage() {
  auto pattern = (fs::path(getenv("HOME")) / "Listi-slot-race-XXXXXX").string();
  assert(mkdtemp(pattern.data()));
  const fs::path root(pattern), target = root / "target";
  fs::create_directory(target);
  Job job{Action::Copy, {}, target.string()};
  struct stat st;
  assert(!lstat(target.c_str(), &st));
  job.expectedDestination = {int32_t(st.st_dev), int64_t(st.st_ino)};
  for (auto name : {"A", "B"}) {
    const auto src = root / name;
    std::ofstream(src) << name;
    job.sources.push_back(src.string());
  }
  std::string id, planDir;
  fs::path named, stage;
  struct stat inserted;
  {
    CopyPlanJournal journal;
    Hooks hooks;
    hooks.report = JobReportStore::ForJob(job, true);
    hooks.captureReceipt = true;
    hooks.saveCopyPlan = [&](const auto &revisions) {
      id = journal.Start(job, revisions);
      planDir = journal.DirectoryPath();
      return id;
    };
    hooks.beginPlannedRoot = [&](const auto &src) { journal.Begin(src); };
    size_t confirms = 0, done = 0, failed = 0;
    hooks.confirmPlannedRoot = [&](const auto &row) {
      assert(row.source == job.sources.front());
      journal.Confirm(row);
      ++confirms;
    };
    hooks.fileDone = [&](const auto &src, const auto &) {
      assert(src == job.sources.front() && confirms == 1 && done == 0);
      ++done;
      named = FindOwnedSegment(target, id);
      stage = LoadMessageStore(named, true).GetString("path", "");
      const int fd = open(stage.c_str(), O_CREAT | O_EXCL | O_WRONLY | O_NOFOLLOW, 0600);
      assert(fd >= 0 && write(fd, "foreign", 7) == 7 && !fsync(fd) && !close(fd));
      assert(!lstat(stage.c_str(), &inserted));
    };
    hooks.fileFailed = [&](const auto &src, const auto &) {
      assert(src == job.sources.back());
      ++failed;
    };
    const auto result = Run(job, hooks);
    assert(done == 1 && confirms == 1 && failed == 1 && result.completed == 1);
    assert(hooks.report->ErrorCount() && hooks.report->FindOutcome(job.sources.back()).status != "copied");
  }
  assert(!lstat(stage.c_str(), &st) && FileRevisionKey(st) == FileRevisionKey(inserted));
  std::ifstream sentinel(stage, std::ios::binary);
  assert(std::string(std::istreambuf_iterator<char>(sentinel), {}) == "foreign");
  assert(fs::exists(target / "A") && !fs::exists(target / "B"));
  std::string title, summary;
  auto plan = JobReportStore::OpenSnapshot(planDir + "/plan.sqlite", title, summary, 1);
  const auto rows = plan->Page(0, 2).outcomes;
  assert(rows.size() == 2 && rows[0].status == "copied" && rows[1].status == "outcome unknown");
  plan.reset();
  const auto orphan = LoadMessageStore(named, true);
  assert(id == orphan.GetString("copy_plan_id", "") && stage == orphan.GetString("path", "") &&
         job.sources.back() == orphan.GetString("source", ""));
  assert(fs::remove(named));
  fs::remove_all(planDir);
  fs::remove_all(root);
  puts("PASS occupied reused stage: external node and bytes intact, no second publication, confirmation or event");
}

int main() {
  char scratch[] = "/tmp/listi-copy-report-XXXXXX";
  assert(mkdtemp(scratch));
  const auto root = fs::canonical(scratch);
  const auto source = root / "source", target = root / "target";
  fs::create_directories(source / "nested");
  fs::create_directories(target / "nested/file"); // Confirmed file-versus-directory failure.
  const auto input = source / "nested/file", output = target / "nested/file";
  std::ofstream(input) << "original";
  struct stat st;
  assert(!lstat(target.c_str(), &st));
  NodeIdentity id{int32_t(st.st_dev), int64_t(st.st_ino)};
  Job copy{Action::Copy, {(source / "nested").string()}, target.string()};
  copy.expectedDestination = id;
  Hooks hooks;
  hooks.report = std::make_shared<JobReportStore>(target.string(), id);
  Run(copy, hooks);
  assert(hooks.report->ErrorCount() && hooks.report->FindOutcome(input.string()).status == "failed");
  auto snapshot = root / "saved.sqlite";
  std::ofstream(snapshot).close();
  hooks.report->SaveSnapshot(snapshot.string(), "Original", "Failed nested file");
  hooks.report.reset();

  std::string title, summary;
  auto report = JobReportStore::OpenSnapshot(snapshot.string(), title, summary);
  assert(title == "Original" && summary == "Failed nested file");
  assert(!report->HasCopyRemainder());
  const auto details = report->Page(0, JobReportStore::kPageSize);
  bool found = false;
  for (const auto &row : details.outcomes) {
    const auto witness = report->RetryFor(row);
    if (row.source != input.string()) {
      assert(witness.revision.empty());
      continue;
    }
    found = true;
    CopyRetry retry{row.source, row.destination, report->copyDestination, witness, report->copyFolder};
    auto refused = [&] {
      try { retry.Check(true); } catch (const std::runtime_error &) { return true; }
      return false;
    };
    assert(refused()); // Occupied on disk.
    assert(fs::remove(output));
    const auto revision = retry.Check(true);
    auto job = retry.Prepare(revision);
    fs::rename(target / "nested", target / "old");
    fs::create_directory(target / "nested");
    assert(refused()); // Replaced nested folder under the same root.
    const auto result = RunComparedCopy(job, {}, revision);
    assert(result.completed == 0 && !result.errors.empty() && !fs::exists(output));
    fs::remove(target / "nested");
    fs::rename(target / "old", target / "nested");
    std::ofstream(input) << "changed content";
    assert(refused());
  }
  assert(found && !details.incomplete && !report->Incomplete());
  // Simulate ambiguous publication and an older snapshot with no entry evidence.
  for (bool hasRows : {false, true}) {
    JobReportStore simulated(target.string(), id);
    if (hasRows) {
      simulated.WriteOutcome({"item", "target", "published-flush-failed", "Directory flush failed."}, true);
      simulated.WriteOutcome({"other", "", "unprocessed", ""}, true);
    }
    const auto path = root / (hasRows ? "uncertain.sqlite" : "empty.sqlite");
    std::ofstream(path).close();
    simulated.SaveSnapshot(path.string(), "Copy", "100% complete");
    auto reopened = JobReportStore::OpenSnapshot(path.string(), title, summary);
    const auto &counts = reopened->CopyOutcomeSummary();
    assert(counts.find(hasRows ? "0 confirmed copied, 0 skipped, 0 failed, 2 unconfirmed" :
                              "outcomes not confirmed") != std::string::npos);
  }
  puts("PASS simulated uncertain publication, unprocessed entry and empty historical snapshot never confirm delivery");
  report.reset();
  TestMissingSegmentReceipt();
  TestOccupiedSegmentStage();
  TestInterruptedSelection(root);
  TestCrashPlan(root / "legacy", true);
  TestCrashPlan(root / "current", false);
  fs::remove_all(root);
  puts("PASS reopened nested-file failure; occupied, replaced-parent and changed-source retries refused");
}
