// SPDX-License-Identifier: MIT
#include "RecoveryInventory.h"
#include "MessageStore.h"
#include "ArchiveEditor.h"
#include "RecoveryReviewWindow.h"
#include "ReadWorker.h"
#include <Application.h>
#include <Button.h>
#include <OS.h>
#include <TextView.h>
#include <Window.h>
#include <atomic>
#include <cerrno>
#include <string_view>
#include <filesystem>
#include <fcntl.h>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <sys/wait.h>
#include <unistd.h>

namespace fs = std::filesystem;
using namespace Listi;

namespace {
void Require(bool ok, const std::string &message) {
  if (!ok)
    throw std::runtime_error(message);
  std::cout << "PASS " << message << '\n';
}
}

static std::string gatedPath;
static std::atomic<bool> gateArmed{false}, entered{false}, releaseProbe{false}, returned{false};
extern "C" int __real_lstat(const char *, struct stat *);
extern "C" int __wrap_lstat(const char *path, struct stat *st) {
  if (gateArmed && gatedPath == path) {
    entered = true;
    while (!releaseProbe)
      snooze(1000);
    const int result = __real_lstat(path, st);
    returned = true;
    return result;
  }
  return __real_lstat(path, st);
}

static std::atomic<bool> archiveGate{false};
extern "C" int __real_access(const char *, int);
extern "C" int __wrap_access(const char *path, int mode) {
  constexpr std::string_view suffix("/Listi_archive_edits");
  const std::string_view name(path);
  if (archiveGate && name.size() >= suffix.size() &&
      name.substr(name.size() - suffix.size()) == suffix) {
    entered = true;
    while (!releaseProbe)
      snooze(1000);
    errno = ENOENT;
    return -1;
  }
  return __real_access(path, mode);
}

static void CheckReviewWindows(const fs::path &inventory, const fs::path &stage) {
  BApplication app("application/x-vnd.Listi-recovery-review-test");
  gatedPath = stage;
  gateArmed = true;
  auto openJournal = [&]() {
    const auto deadline = system_time() + 2000000;
    auto *window = OpenRecoveryReview(BRect(0, 0, 640, 480), inventory);
    while (system_time() < deadline) {
      if (window->LockWithTimeout(20000) != B_OK)
        continue;
      auto *text = dynamic_cast<BTextView *>(window->FindView("recovery records"));
      if (text && std::string(text->Text()).find(gatedPath) != std::string::npos &&
          std::string(text->Text()).find("Identity not checked") != std::string::npos)
        return window; // caller holds the lock
      window->Unlock();
      snooze(10000);
    }
    throw std::runtime_error("Recovery journal not displayed within two seconds");
  };
  auto *first = openJournal();
  Require(!entered, "opening review displays journal without probing the staging volume");
  auto *check = dynamic_cast<BButton *>(first->FindView("check paths"));
  Require(check && check->IsEnabled() && check->Invoke() == B_OK,
          "user can request optional local identity checks");
  first->Unlock();
  auto deadline = system_time() + 2000000;
  while (!entered && system_time() < deadline)
    snooze(1000);
  Require(entered, "controlled stage lstat is pending");
  auto *second = openJournal();
  second->Unlock();
  deadline = system_time() + 2000000;
  Require(first->LockWithTimeout(1000000) == B_OK, "blocked review looper remains available");
  first->Quit();
  Require(system_time() < deadline && !releaseProbe, "blocked review closes before probe returns");
  releaseProbe = true;
  deadline = system_time() + 2000000;
  while (!returned && system_time() < deadline)
    snooze(1000);
  Require(returned && second->LockWithTimeout(1000000) == B_OK, "late probe returned after close");
  auto *text = dynamic_cast<BTextView *>(second->FindView("recovery records"));
  Require(text && std::string(text->Text()).find("Identity not checked") != std::string::npos,
          "second review retains its own journal-only snapshot");
  second->Quit();
  Require(DrainReadWorkers(2000000), "closed review readers exit after I/O returns");
  gateArmed = false;

  entered = releaseProbe = false;
  archiveGate = true;
  ResumeArchiveEditors("");
  deadline = system_time() + 2000000;
  while (!entered && system_time() < deadline)
    snooze(1000);
  Require(entered, "archive recovery listing is blocked in controlled storage read");
  BWindow *archive = nullptr;
  for (int32 i = 0; i < app.CountWindows(); ++i) {
    auto *candidate = app.WindowAt(i);
    if (candidate && candidate->Title() && std::string(candidate->Title()) == "Listi: Resume archive edits")
      archive = candidate;
  }
  deadline = system_time() + 2000000;
  Require(archive && archive->LockWithTimeout(1000000) == B_OK && archive->QuitRequested(),
          "archive recovery accepts close while its listing is blocked");
  archive->Quit();
  Require(system_time() < deadline && !releaseProbe, "archive recovery closed before read returned");
  releaseProbe = true;
  Require(DrainReadWorkers(2000000), "late archive listing retires after its window closes");
  archiveGate = false;
}

enum class InitialFault { None, Cut, FileSync, DirectorySync };
static InitialFault initialFault;
static fs::path faultFolder;
static bool IsInitialJournal(int fd, bool directory) {
  struct stat opened, expected;
  if (fstat(fd, &opened)) return false;
  if (directory) {
    return !stat(faultFolder.c_str(), &expected) && opened.st_dev == expected.st_dev &&
           opened.st_ino == expected.st_ino;
  }
  if (!S_ISREG(opened.st_mode)) return false;
  for (const auto &file : fs::directory_iterator(faultFolder)) {
    if (!stat(file.path().c_str(), &expected) &&
        expected.st_dev == opened.st_dev && expected.st_ino == opened.st_ino &&
        file.path().filename().string().size() == 13)
      return true;
  }
  return false;
}
extern "C" ssize_t __real_write(int, const void *, size_t);
extern "C" ssize_t __wrap_write(int fd, const void *data, size_t bytes) {
  if (initialFault == InitialFault::Cut && bytes && IsInitialJournal(fd, false)) {
    if (__real_write(fd, data, 1) == 1) _exit(43);
    _exit(3);
  }
  return __real_write(fd, data, bytes);
}
extern "C" int __real_fsync(int);
extern "C" int __wrap_fsync(int fd) {
  const bool directory = initialFault == InitialFault::DirectorySync;
  if ((directory || initialFault == InitialFault::FileSync) && IsInitialJournal(fd, directory)) {
    initialFault = InitialFault::None;
    errno = EIO;
    return -1;
  }
  return __real_fsync(fd);
}
static void CheckInitialFailure(const fs::path &root, InitialFault fault) {
  const auto folder = root / ("initial-" + std::to_string(int(fault)));
  fs::create_directory(folder);
  const auto inventory = folder / "inventory";
  Require(!mkdir(inventory.c_str(), 0700), "initial-fault inventory reserved");
  const auto source = folder / "source", destination = folder / "destination";
  std::ofstream(source) << "source-original";
  std::ofstream(destination) << "destination-original";
  struct stat sourceBefore, destinationBefore;
  Require(!lstat(source.c_str(), &sourceBefore) && !lstat(destination.c_str(), &destinationBefore),
          "original node identities captured");
  const auto child = fork();
  if (!child) {
    faultFolder = inventory;
    initialFault = fault;
    try {
      RecoveryRecord record("copy", folder, ".listi-copy-", source, destination, inventory, "plan-test");
      std::ofstream(record.Stage()) << "must never reach stage creation";
      _exit(2);
    } catch (const std::runtime_error &) {
      _exit(initialFault == InitialFault::None ? 43 : 4);
    }
  }
  int status;
  Require(child > 0 && waitpid(child, &status, 0) == child && WIFEXITED(status) &&
              WEXITSTATUS(status) == 43, "torn initial intent or refused sync stops stage creation");
  std::optional<PartialCopyReview> partial;
  const auto review = ReviewRecovery(inventory, RecoveryReview::CheckLocalPaths, nullptr, &partial);
  const bool cut = fault == InitialFault::Cut;
  auto unchanged = [](const fs::path &path, const struct stat &before, const char *text) {
    struct stat st;
    std::ifstream data(path);
    std::string actual{std::istreambuf_iterator<char>(data), {}};
    return !lstat(path.c_str(), &st) && st.st_ino == before.st_ino &&
           st.st_dev == before.st_dev && actual == text;
  };
  Require(!partial && (cut ? review.find("Unreadable recovery record") != std::string::npos :
                            review == "No pending recovery records.") &&
              std::distance(fs::directory_iterator(folder), fs::directory_iterator()) == 3 &&
              unchanged(source, sourceBefore, "source-original") &&
              unchanged(destination, destinationBefore, "destination-original"),
          "initial fault leaves original nodes present, no stage and no replay authority");
}

static void CheckPlannedLog(const fs::path &root) {
  const auto dir = root / "planned-inventory";
  const auto src = root / "input", dst = root / "output";
  std::ofstream(src) << "original";
  const pid_t child = fork();
  if (child == 0) {
    RecoveryRecord record("copy", root, ".listi-copy-", src, dst, dir, "plan-test");
    const auto leaf = fs::directory_iterator(dir)->path().filename();
    const auto path = dir / leaf;
    struct stat header, writing, stage;
    if (lstat(path.c_str(), &header)) _exit(1);
    std::ofstream(record.Stage()) << "original";
    if (lstat(record.Stage().c_str(), &stage)) _exit(2);
    record.Advance(RecoveryPhase::Writing, &stage);
    if (lstat(path.c_str(), &writing) || header.st_ino != writing.st_ino ||
        header.st_size >= writing.st_size ||
        ReviewRecovery(dir, RecoveryReview::CheckLocalPaths).find("Writing or verifying; not published") == std::string::npos)
      _exit(3);
    record.PrepareCopyPublication();
    // The writer dies after creating the destination and before confirming it.
    std::ofstream(dst) << "delivered";
    _exit(42);
  }
  int status;
  Require(child > 0 && waitpid(child, &status, 0) == child &&
          WIFEXITED(status) && WEXITSTATUS(status) == 42,
          "planned copy syncs successive records on one identified inode");
  const auto path = fs::directory_iterator(dir)->path();
  const auto oldReader = LoadMessageStore(path);
  Require(oldReader.GetInt32("phase", -1) > int(RecoveryPhase::Published) &&
              std::string(oldReader.GetString("destination", "")) == dst.string(),
          "legacy reader sees paths but cannot mistake a planned publication for unprocessed work");
  std::optional<PartialCopyReview> partial;
  auto review = [&] { return ReviewRecovery(dir, RecoveryReview::CheckLocalPaths, nullptr, &partial); };
  const auto reported = review();
  Require(!partial && reported.find("Uncertain publication") != std::string::npos &&
              reported.find("Recorded identity matches") != std::string::npos,
          "restarted reader identifies stage but offers no replay after unconfirmed planned publication");
  const auto intactSize = fs::file_size(path);
  // Alter a byte in an otherwise complete checksum, then cut the suffix.
  std::fstream damage(path, std::ios::in | std::ios::out | std::ios::binary);
  damage.seekp(-1, std::ios::end); damage.put('!'); damage.close();
  const auto corrupt = review();
  fs::resize_file(path, intactSize - 1);
  Require(!partial && corrupt == review() && !partial &&
              corrupt.find("Incomplete or damaged phase record") != std::string::npos &&
              corrupt.find(src) != std::string::npos && corrupt.find(dst) != std::string::npos &&
              fs::file_size(src) == 8 && fs::file_size(dst) == 9,
          "corrupt and torn suffixes preserve both paths for manual review only");
}

// The reusable record must be independently useful when the job report is
// not available. No lookup here uses a plan writer, a queue or a prior process.
static void WriteSegmentStage(RecoveryRecord &record, std::string text) {
  int fd = open(record.Stage().c_str(), O_CREAT | O_EXCL | O_RDWR, 0600);
  struct stat stage;
  Require(fd >= 0 && !fstat(fd, &stage), "fresh fixture stage claimed exclusively");
  record.Advance(RecoveryPhase::Writing, &stage);
  Require(write(fd, text.data(), text.size()) == ssize_t(text.size()) &&
              !fsync(fd) && !close(fd), "fixture stage written");
}
static void CleanSegmentStage(RecoveryRecord &record, const fs::path &root) {
  const int parent = open(root.c_str(), O_RDONLY | O_DIRECTORY);
  Require(parent >= 0 && !unlink(record.Stage().c_str()) && !fsync(parent) && !close(parent),
          "stage cleanup durable before retirement");
  record.Retire();
}
static void TestJobSegment(const fs::path &root) {
  const auto dir = root / "segment-inventory";
  CopyJournalSlot slot;
  const auto first = root / "first-target", second = root / "second-target";
  RecoveryRecord a("copy", root, ".listi-copy-", root / "sourceA", first, dir, "plan-one", &slot);
  WriteSegmentStage(a, "first");
  a.PrepareCopyPublication();
  CleanSegmentStage(a, root);
  const auto named = fs::directory_iterator(dir)->path();
  struct stat old, now;
  Require(!lstat(named.c_str(), &old), "durable reusable record exists");
  auto report = ReviewRecovery(dir, RecoveryReview::JournalOnly);
  Require(report.find("Retired segment") != std::string::npos && report.find(first) != std::string::npos &&
              report.find("Uncertain publication") == std::string::npos,
          "cleared stage retains actual paths without claiming a plan receipt");
  Require(slot.AwaitingReceipt((root / "sourceA").string()), "slot cannot be reused before confirmation");
  slot.ConfirmReceipt((root / "sourceA").string());
  RecoveryRecord b("copy", root, ".listi-copy-", root / "sourceB", second, dir, "plan-one", &slot);
  Require(b.Stage() == a.Stage() && !lstat(named.c_str(), &now) && old.st_dev == now.st_dev && old.st_ino == now.st_ino,
          "later item reuses the discoverable name and record, not any old stage inode");
  WriteSegmentStage(b, "second");
  b.PrepareCopyPublication();
  std::ofstream(second) << "partial";
  auto reader = LoadMessageStore(named);
  Require(reader.GetInt32("phase", -1) > int(RecoveryPhase::Published) &&
              b.Stage() == reader.GetString("path", "") &&
              std::string(reader.GetString("source", "")).find("plan-one") != std::string::npos,
          "old reader has stable stage and plan, not a fabricated current filename");
  std::optional<PartialCopyReview> partial;
  report = ReviewRecovery(dir, RecoveryReview::CheckLocalPaths, nullptr, &partial);
  Require(!partial && report.find(second) != std::string::npos && report.find(first) == std::string::npos &&
              report.find("Recorded identity matches") != std::string::npos &&
              report.find("Uncertain publication") != std::string::npos,
          "latest active phase, correct paths and bound stage without replay");
  b.NoteFailure(false);
  RecoveryRecord c("copy", root, ".listi-copy-", root / "sourceC", root / "third-target", dir, "plan-one", &slot);
  Require(c.Stage() != b.Stage(), "failed slot never donated to later roots");
  WriteSegmentStage(c, "third");
  c.PrepareCopyPublication();
  CleanSegmentStage(c, root);
  slot.ConfirmReceipt((root / "sourceC").string());
  slot.Close();
  report = ReviewRecovery(dir, RecoveryReview::CheckLocalPaths, nullptr, &partial);
  Require(!partial && fs::exists(b.Stage()) && fs::file_size(second) == 7 &&
              report.find(second) != std::string::npos && report.find("Failed or interrupted") != std::string::npos,
          "later success and job closure cannot retire earlier unknown publication");
}

static void TestCutSegment(const fs::path &root) {
  const auto dir = root / "cut-segment";
  const auto source = root / "cut-source", dest = root / "cut-target";
  const pid_t child = fork();
  if (!child) {
    CopyJournalSlot slot;
    RecoveryRecord r("copy", root, ".listi-copy-", source, dest, dir, "cut-plan", &slot);
    WriteSegmentStage(r, "bound data");
    faultFolder = dir;
    initialFault = InitialFault::Cut;
    r.PrepareCopyPublication();
    _exit(1); // A torn frame must never authorize final-name creation.
  }
  int status;
  Require(child > 0 && waitpid(child, &status, 0) == child && WIFEXITED(status) && WEXITSTATUS(status) == 43,
          "writer died inside publication frame");
  std::optional<PartialCopyReview> partial;
  const auto report = ReviewRecovery(dir, RecoveryReview::CheckLocalPaths, nullptr, &partial);
  Require(!partial && !fs::exists(dest) && report.find("Damaged job journal") != std::string::npos &&
              report.find("Uncertain publication") != std::string::npos &&
              report.find(source) != std::string::npos && report.find(dest) != std::string::npos,
          "torn tail conservatively retains last bound paths and never advertises success or replay");
}

int main() try {
  char temp[] = "/tmp/Listi-inventory-XXXXXX";
  if (!mkdtemp(temp))
    return 2;
  const fs::path root = fs::canonical(temp);
  for (auto fault : {InitialFault::Cut, InitialFault::FileSync, InitialFault::DirectorySync})
    CheckInitialFailure(root, fault);
  CheckPlannedLog(root);
  // Different private inventories may reserve the same suffix. The crash
  // fixtures deliberately retain their stages, so give each its own target.
  fs::create_directory(root / "job");
  fs::create_directory(root / "cut");
  TestJobSegment(root / "job");
  TestCutSegment(root / "cut");
  const auto stage = root / ".Listi-archive-stage-fixture";
  const auto inventory = root / "private-inventory";
  const auto child = fork();
  if (!child) {
    struct stat st;
    if (mkdir(stage.c_str(), 0700) || lstat(stage.c_str(), &st))
      _exit(22);
    RecoveryRecord record("archive", stage, st, inventory);
    std::ofstream(stage / "data") << "owned staging";
    _exit(21);
  }
  int status;
  Require(child > 0 && waitpid(child, &status, 0) == child &&
              WIFEXITED(status) && WEXITSTATUS(status) == 21,
          "stage owner died after writing a durable inventory record");
  auto report = ReviewRecovery(inventory, RecoveryReview::CheckLocalPaths);
  Require(report.find(stage) != std::string::npos &&
              report.find("identity matches") != std::string::npos &&
              fs::is_regular_file(stage / "data"),
          "fresh process reviews retained stage without modifying it");
  CheckReviewWindows(inventory, stage);
  const auto moved = root / "moved";
  fs::rename(stage, moved);
  fs::create_directory(stage);
  std::ofstream(stage / "unrelated") << "unrelated replacement";
  report = ReviewRecovery(inventory, RecoveryReview::CheckLocalPaths);
  Require(report.find("identity changed") != std::string::npos &&
              fs::is_regular_file(stage / "unrelated") &&
              fs::is_regular_file(moved / "data"),
          "same-named replacement is not identified or removed");
  const auto journal = root / ".listi-recovery-rename-fixture";
  std::ofstream(journal) << "manual review";
  struct stat st;
  if (lstat(journal.c_str(), &st))
    return 2;
  RecoveryRecord completed("rename", journal, st, inventory);
  completed.Retire();
  Require(ReviewRecovery(inventory, RecoveryReview::CheckLocalPaths).find("Bulk rename journal") == std::string::npos &&
              fs::is_regular_file(journal),
          "successful operation retires only its private record");
  fs::remove_all(root);
  return 0;
} catch (const std::exception &error) {
  std::cerr << error.what() << '\n';
  return 1;
}
