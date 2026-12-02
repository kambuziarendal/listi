// SPDX-License-Identifier: MIT
#include "CopyReportHistory.h"
#include "ComparedCopyJob.h"
#include <cassert>
#include <filesystem>
#include <fstream>
#include <unistd.h>

using namespace Listi;
namespace fs = std::filesystem;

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
  fs::remove_all(root);
  puts("PASS reopened nested-file failure; occupied, replaced-parent and changed-source retries refused");
}
