// SPDX-License-Identifier: MIT
#include "CopyReportHistory.h"
#include "ComparedCopyJob.h"
#include <cassert>
#include <filesystem>
#include <fstream>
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
  TestInterruptedSelection(root);
  fs::remove_all(root);
  puts("PASS reopened nested-file failure; occupied, replaced-parent and changed-source retries refused");
}
