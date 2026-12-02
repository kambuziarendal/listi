// SPDX-License-Identifier: MIT
#include "BulkRename.h"
#include "FileActionHistory.h"
#include "JobSnapshot.h"
#include "OperationQueue.h"
#include "PreviewPinBudget.h"
#include <Application.h>
#include <FindDirectory.h>
#include <LayoutBuilder.h>
#include <Path.h>
#include <Window.h>
#include <atomic>
#include <cassert>
#include <cerrno>
#include <fcntl.h>
#include <filesystem>
#include <fstream>
#include <fs_attr.h>
#include <iterator>
#include <set>
#include <sys/stat.h>
#include <utime.h>

namespace fs = std::filesystem;
using namespace Listi;

namespace {
std::atomic<int> watchedFD{-1};
std::atomic<int> dataReadAttempts{0};
bool DenyMeasuredRead(int fd) {
  const int watch = watchedFD.load();
  if (watch < 0)
    return false;
  struct stat measured{}, current{};
  const int saved = errno;
  const bool same = !fstat(watch, &measured) && !fstat(fd, &current) &&
                    measured.st_dev == current.st_dev && measured.st_ino == current.st_ino;
  errno = saved;
  if (same) {
    ++dataReadAttempts;
    errno = EIO; // A failed attempt is still a payload read for this assertion.
  }
  return same;
}
}
extern "C" ssize_t __real_read(int, void *, size_t);
extern "C" ssize_t __real_pread(int, void *, size_t, off_t);
extern "C" ssize_t __wrap_read(int fd, void *buffer, size_t size) {
  return DenyMeasuredRead(fd) ? -1 : __real_read(fd, buffer, size);
}
extern "C" ssize_t __wrap_pread(int fd, void *buffer, size_t size, off_t pos) {
  return DenyMeasuredRead(fd) ? -1 : __real_pread(fd, buffer, size, pos);
}

extern "C" ssize_t __real_fs_read_attr(int, const char *, uint32, off_t, void *, size_t);
extern "C" ssize_t __wrap_fs_read_attr(int fd, const char *name, uint32 type, off_t pos, void *buffer, size_t size) {
  return DenyMeasuredRead(fd) ? -1 : __real_fs_read_attr(fd, name, type, pos, buffer, size);
}

namespace {
struct File {
  struct stat identity{};
  std::string bytes;

  void Verify(const fs::path &path) const {
    struct stat now{};
    assert(lstat(path.c_str(), &now) == 0);
    assert(now.st_dev == identity.st_dev && now.st_ino == identity.st_ino);
    std::ifstream stream(path, std::ios::binary);
    assert(stream);
    const std::string actual{std::istreambuf_iterator<char>(stream), {}};
    assert(actual == bytes);
  }
};

File ReadBack(const fs::path &path, const std::string &bytes) {
  File file{{}, bytes};
  assert(lstat(path.c_str(), &file.identity) == 0);
  file.Verify(path);
  return file;
}

File Create(const fs::path &path, const std::string &bytes) {
  assert(!fs::exists(path));
  std::ofstream stream(path, std::ios::binary);
  stream << bytes;
  stream.close();
  assert(stream);
  return ReadBack(path, bytes);
}

class Harness : public BWindow {
public:
  OperationQueue queue;
  Harness() : BWindow(BRect(10, 10, 710, 260), "File history test", B_TITLED_WINDOW, 0),
              queue(BMessenger(this)) {
    BLayoutBuilder::Group<>(this, B_VERTICAL).Add(queue.View());
    queue.Start();
  }
  void MessageReceived(BMessage *message) override {
    if (message->what != kQueueWake)
      BWindow::MessageReceived(message);
  }

  // The test is the single consumer. Read the worker's actual completion
  // message; Busy() alone does not certify which operation completed.
  void Finish(int64 operation, bool complete = true, bool skipConflict = false) {
    assert(operation > 0);
    int conflicts = 0;
    for (bigtime_t until = system_time() + 10000000; system_time() < until;) {
      for (auto &event : queue.TakeEvents()) {
        if (event.what == kConflict) {
          assert(skipConflict && ++conflicts == 1);
          assert(queue.Busy());
          assert(!queue.CanUndoFileAction() && !queue.CanRedoFileAction());
          assert(!queue.EnqueueFileUndo() && !queue.EnqueueFileRedo());
          assert(queue.Answer(Decision::Skip, event.GetInt64("request", -1)));
        }
        if (event.what == kJobDone) {
          assert(event.GetInt64("operation", 0) == operation);
          assert(event.GetBool("complete", !complete) == complete);
          assert(conflicts == (skipConflict ? 1 : 0));
          return;
        }
      }
      snooze(10000);
    }
    fprintf(stderr, "Timed out waiting for operation %lld\n", (long long)operation);
    abort();
  }

  int64 Rename(const fs::path &from, const fs::path &to, bool success = true) {
    Job job{Action::Rename, {from.string()}, from.parent_path().string()};
    FreezeLocalJob(job, job.destination);
    job.destination = to.string();
    const auto id = queue.Enqueue(job);
    Finish(id, success);
    return id;
  }

  void Replay(bool redo, bool success = true) {
    assert(redo ? queue.CanRedoFileAction() : queue.CanUndoFileAction());
    const auto operation = redo ? queue.EnqueueFileRedo() : queue.EnqueueFileUndo();
    if (!operation && !success)
      return; // Rejection at admission is safe too.
    Finish(operation, success);
  }
};

void TestDepth(Harness &h, const fs::path &dir) {
  auto name = [&](int i) { return dir / ("name-" + std::to_string(i)); };
  const auto original = Create(name(0), std::string("a\0b", 3));
  for (int i = 1; i <= 11; ++i)
    h.Rename(name(i - 1), name(i));
  ReadBack(name(11), original.bytes);
  for (int i = 11; i > 1; --i) {
    h.Replay(false);
    assert(!fs::exists(name(i)));
    ReadBack(name(i - 1), original.bytes);
  }
  assert(!h.queue.CanUndoFileAction() && !h.queue.EnqueueFileUndo());
  for (int i = 1; i < 11; ++i) {
    h.Replay(true);
    assert(!fs::exists(name(i)));
    ReadBack(name(i + 1), original.bytes);
  }
  assert(!h.queue.CanRedoFileAction() && !h.queue.EnqueueFileRedo());

  h.Replay(false);
  h.Rename(name(10), dir / "branch");
  assert(!h.queue.CanRedoFileAction() && !h.queue.EnqueueFileRedo());
  ReadBack(dir / "branch", original.bytes);
  assert(!fs::exists(name(11)));
  puts("PASS 11 consecutive renames on one file; ten undo/redo levels; new rename cuts redo");
}

void TestConflicts(Harness &h, const fs::path &dir) {
  for (bool redo : {false, true}) {
    for (bool replaced : {false, true}) {
      auto original = dir / "original", renamed = dir / "renamed", held = dir / "held";
      const auto file = Create(original, "selected bytes");
      h.Rename(original, renamed);
      if (redo)
        h.Replay(false);
      const auto current = redo ? original : renamed;
      const auto target = redo ? renamed : original;
      const auto currentFile = ReadBack(current, file.bytes);
      if (replaced) {
        fs::rename(current, held);
        const auto twin = Create(current, file.bytes);
        h.Replay(redo, false);
        twin.Verify(current);
        currentFile.Verify(held);
        assert(!fs::exists(target));
        fs::remove(held);
      } else {
        const auto occupant = Create(target, "unrelated occupant");
        h.Replay(redo, false);
        occupant.Verify(target);
        currentFile.Verify(current);
        fs::remove(target);
      }
      fs::remove(current);
    }
  }
  puts("PASS undo and redo both refuse an occupied target or a byte-identical replacement inode");
}

void TestSameNodeEdit(Harness &h, const fs::path &dir, bool redo) {
  fs::create_directory(dir);
  const auto before = dir / "before", after = dir / "after";
  const auto file = Create(before, "old bytes");
  // Give the unchanged file an unmistakably older mtime, even on a busy system.
  utimbuf oldTimes{1000000000, 1000000000};
  assert(utime(before.c_str(), &oldTimes) == 0);
  h.Rename(before, after);
  if (redo)
    h.Replay(false);
  const auto &current = redo ? before : after;
  auto edited = ReadBack(current, file.bytes);
  edited.bytes[0] = 'X';
  const int fd = open(current.c_str(), O_WRONLY | O_NOFOLLOW | O_CLOEXEC);
  assert(fd >= 0 && pwrite(fd, edited.bytes.data(), 1, 0) == 1 && close(fd) == 0);
  h.Replay(redo, false);
  edited.Verify(current); // Same inode and length, competing bytes retained.
  assert(!fs::exists(redo ? after : before));
  printf("PASS %s refuses a same-inode, same-length edit\n", redo ? "redo" : "undo");
}

void TestPublicationRace(const fs::path &dir, bool redo) {
  assert(fs::create_directory(dir));
  const auto oldName = dir / "before", newName = dir / "after";
  const auto file = Create(oldName, std::string("original\0bytes", 14));
  Job rename{Action::Rename, {oldName.string()}, dir.string()};
  FreezeLocalJob(rename, dir.string());
  rename.destination = newName.string();
  Hooks hooks;
  hooks.captureFileHistory = true;
  FileActionHistory history;
  auto forward = Run(rename, hooks);
  assert(forward.completed == 1 && forward.errors.empty());
  history.Finish(HistoryDirection::Forward, rename, forward);
  assert(history.Next(HistoryDirection::Undo));
  if (redo) {
    const Job undo = *history.Next(HistoryDirection::Undo);
    auto result = Run(undo, hooks);
    assert(result.completed == 1 && result.errors.empty());
    history.Finish(HistoryDirection::Undo, undo, result);
  }

  const auto direction = redo ? HistoryDirection::Redo : HistoryDirection::Undo;
  const auto &source = redo ? oldName : newName;
  const auto &target = redo ? newName : oldName;
  assert(history.Next(direction));
  const Job replay = *history.Next(direction);
  File competitor{{}, "other writer"};
  bool inserted = false;
  hooks.progress = [&](const std::string &path, uint64_t) {
    if (path != target.string())
      return;
    // Publication notification is after capture, not just after job admission.
    assert(!inserted && !fs::exists(source));
    int fd = open(target.c_str(), O_CREAT | O_EXCL | O_WRONLY | O_CLOEXEC, 0600);
    assert(fd >= 0 && write(fd, competitor.bytes.data(), competitor.bytes.size()) ==
                      ssize_t(competitor.bytes.size()));
    assert(fstat(fd, &competitor.identity) == 0 && close(fd) == 0);
    inserted = true;
  };
  auto refused = Run(replay, hooks);
  assert(inserted && !refused.completed && !refused.errors.empty() && !refused.bulkRenameRecoveryNeeded);
  competitor.Verify(target);
  ReadBack(source, file.bytes); // A safe BFS rollback may republish a new inode.
  history.Finish(direction, replay, refused);
  assert(!history.Next(HistoryDirection::Undo) && !history.Next(HistoryDirection::Redo));
  printf("PASS %s refuses a competitor at publication; occupant inode/bytes and original bytes retained\n",
         redo ? "redo" : "undo");
}

void TestMove(Harness &h, const fs::path &dir, bool partial) {
  const auto source = dir / "source", dest = dir / "dest";
  fs::create_directories(source);
  fs::create_directories(dest);
  const auto a = Create(source / "a", "alpha"), b = Create(source / "b", "beta");
  File occupant;
  if (partial)
    occupant = Create(dest / "b", "another file");
  Job job{Action::Move, {(source / "a").string(), (source / "b").string()}, dest.string()};
  FreezeLocalJob(job, job.destination);
  h.Finish(h.queue.Enqueue(job), !partial, partial);

  auto verify = [&](bool forward) {
    ReadBack((forward ? dest : source) / "a", a.bytes);
    assert(!fs::exists((forward ? source : dest) / "a"));
    if (partial) {
      b.Verify(source / "b");
      occupant.Verify(dest / "b");
    } else {
      ReadBack((forward ? dest : source) / "b", b.bytes);
      assert(!fs::exists((forward ? source : dest) / "b"));
    }
  };
  auto refuseLateConflict = [&](bool redo) {
    const auto &current = redo ? source : dest;
    const auto &target = redo ? dest : source;
    const auto first = ReadBack(current / "a", a.bytes);
    const auto second = ReadBack(current / "b", b.bytes);
    const auto late = Create(target / "b", "arrived after the move");
    h.Replay(redo, false);
    first.Verify(current / "a");
    second.Verify(current / "b");
    late.Verify(target / "b");
    assert(!fs::exists(target / "a") && fs::remove(target / "b"));
  };
  verify(true);
  if (!partial)
    refuseLateConflict(false);
  h.Replay(false);
  verify(false);
  if (!partial)
    refuseLateConflict(true);
  h.Replay(true);
  verify(true);
  puts(partial ? "PASS partial move: only delivered entry replayed; skipped source and occupant untouched"
               : "PASS two selected files move together, in one undo and one redo, exact bytes");
}

void TestReplacedParent(Harness &h, const fs::path &dir, bool redo, bool replaceSource) {
  const auto from = dir / "from", to = dir / "to", held = dir / "held";
  fs::create_directories(from);
  fs::create_directories(to);
  const auto file = Create(from / "item", "selected");
  Job move{Action::Move, {(from / "item").string()}, to.string()};
  FreezeLocalJob(move, move.destination);
  h.Finish(h.queue.Enqueue(move));
  if (redo)
    h.Replay(false);
  const auto &current = redo ? from : to;
  const auto &target = redo ? to : from;
  const auto before = ReadBack(current / "item", file.bytes);
  const auto &replace = replaceSource ? current : target;
  fs::rename(replace, held);
  assert(fs::create_directory(replace));
  if (replaceSource)
    fs::rename(held / "item", current / "item"); // Same leaf and inode, different containing folder.
  h.Replay(redo, false);
  before.Verify(current / "item");
  assert(fs::is_empty(target) && fs::is_empty(held));
  printf("PASS %s refuses a replacement %s parent\n", redo ? "redo" : "undo",
         replaceSource ? "source" : "target");
}

void TestCopyBranch(Harness &h, const fs::path &dir) {
  fs::create_directories(dir / "destination");
  const auto file = Create(dir / "one", "not undoable as a copy");
  h.Rename(dir / "one", dir / "two");
  h.Replay(false);
  assert(h.queue.CanRedoFileAction());
  Job copy{Action::Copy, {(dir / "one").string()}, (dir / "destination").string()};
  FreezeLocalJob(copy, copy.destination);
  h.Finish(h.queue.Enqueue(copy));
  assert(!h.queue.CanRedoFileAction() && !h.queue.EnqueueFileRedo());
  ReadBack(dir / "one", file.bytes);
  ReadBack(dir / "destination" / "one", file.bytes);
  assert(!fs::exists(dir / "two"));
  puts("PASS successful non-undoable copy starts a new branch without restoring a stale redo");
}

void TestBulkSwap(Harness &h, const fs::path &dir) {
  const auto a = dir / "swap-a", b = dir / "swap-b";
  Create(a, "first");
  Create(b, "second");
  BulkRenameOptions options;
  options.overrides = {{a.string(), "swap-b"}, {b.string(), "swap-a"}};
  auto preview = PreviewBulkRename(FreezeBulkRename(dir.string(), {a.string(), b.string()}), options);
  assert(preview.HasValidChanges());
  h.Finish(h.queue.Enqueue(preview.job));
  auto verify = [&](bool swapped) {
    for (const auto &path : {a, b}) {
      std::ifstream stream(path, std::ios::binary);
      assert(stream);
      const std::string bytes{std::istreambuf_iterator<char>(stream), {}};
      assert(bytes == ((path == a) != swapped ? "first" : "second"));
    }
  };
  verify(true);
  h.Replay(false);
  verify(false);
  h.Replay(true);
  verify(true);
  puts("PASS both members of a bulk swap are undone and redone as one job");
}
void TestForwardReads(const fs::path &dir) {
  fs::create_directory(dir);
  const auto dest = dir / "destination";
  fs::create_directory(dest);
  const std::string attrValue = "typed BFS metadata";
  fs::path current = dir / "source";
  const auto file = Create(current, std::string("L\0R", 3));
  const int handle = open(current.c_str(), O_RDWR | O_NOFOLLOW | O_CLOEXEC);
  assert(handle >= 0);
  assert(fs_write_attr(handle, "Listi:read-test", B_STRING_TYPE, 0, attrValue.data(),
                       attrValue.size()) == ssize_t(attrValue.size()));
  char sampled = 0;
  watchedFD = handle;
  assert(read(handle, &sampled, 1) < 0 && pread(handle, &sampled, 1, 0) < 0);
  assert(fs_read_attr(handle, "Listi:read-test", B_STRING_TYPE, 0, &sampled, 1) < 0);
  watchedFD = -1;
  assert(dataReadAttempts == 3); // All three native linker probes are active.
  for (Action action : {Action::Rename, Action::Move}) {
    const auto next = action == Action::Rename ? dir / "renamed" : dest / "renamed";
    Job job{action, {current.string()}, next.parent_path().string()};
    FreezeLocalJob(job, job.destination);
    if (action == Action::Rename)
      job.destination = next.string();
    Hooks hooks;
    hooks.captureFileHistory = true;
    dataReadAttempts = 0;
    watchedFD = handle;
    auto result = Run(job, hooks);
    watchedFD = -1;
    assert(dataReadAttempts == 0 && result.completed == 1 && result.errors.empty());
    assert(result.localHistoryUndo && result.localHistoryUndo->rows.size() == 1);
    assert(!fs::exists(current));
    file.Verify(next);
    char attr[64]{};
    assert(fs_read_attr(handle, "Listi:read-test", B_STRING_TYPE, 0, attr, sizeof(attr)) ==
           ssize_t(attrValue.size()) && std::string(attr, attrValue.size()) == attrValue);
    current = next;
  }
  assert(close(handle) == 0);
  puts("PASS eligible forward rename and same-volume move record undo with zero selected-file data or attribute reads");
}

std::vector<std::unique_ptr<PreviewPinBudget>> ReserveAllPins() {
  std::vector<std::unique_ptr<PreviewPinBudget>> pins;
  try {
    for (;;)
      pins.emplace_back(std::make_unique<PreviewPinBudget>());
  } catch (const std::runtime_error &error) {
    assert(std::string(error.what()) == "Live file identity limit reached.");
  }
  return pins;
}

// Check only our real, uniquely named BFS fixture nodes, never incidental
// descriptors used by app_server or other services during window teardown.
using Node = std::pair<dev_t, ino_t>;
int OpenFixtureDescriptors(const std::set<Node> &nodes) {
  int count = 0;
  const auto limit = sysconf(_SC_OPEN_MAX);
  assert(limit > 0);
  for (int fd = 0; fd < limit; ++fd) {
    struct stat st{};
    if (!fstat(fd, &st) && nodes.count({st.st_dev, st.st_ino}))
      ++count;
  }
  return count;
}

void TestPinLifetime(const fs::path &dir) {
  fs::create_directory(dir);
  auto pins = ReserveAllPins();
  const size_t capacity = pins.size();
  assert(capacity >= 2);
  auto h = new Harness;
  h->Show();
  auto &q = h->queue;

  // Exhausting undo capacity must not turn a normal rename into an error.
  const auto unpinned = Create(dir / "before", "no pins left");
  const auto noPins = h->Rename(dir / "before", dir / "after");
  const auto unavailable = q.Report(noPins);
  assert(unavailable && unavailable->summary.find("Undo unavailable for this job") != std::string::npos);
  unpinned.Verify(dir / "after");
  assert(!fs::exists(dir / "before") && !q.CanUndoFileAction());

  pins.pop_back();
  pins.pop_back();
  fs::create_directory(dir / "directory");
  const auto child = Create(dir / "directory" / "child", "not a regular file action");
  h->Rename(dir / "directory", dir / "renamed-directory");
  child.Verify(dir / "renamed-directory" / "child");
  assert(!q.CanUndoFileAction());
  fs::create_symlink("after", dir / "link");
  h->Rename(dir / "link", dir / "renamed-link");
  assert(fs::read_symlink(dir / "renamed-link") == "after" && !q.CanUndoFileAction());
  unpinned.Verify(dir / "after");

  const auto to = dir / "target";
  fs::create_directory(to);
  std::vector<fs::path> sources;
  std::vector<std::string> paths;
  std::set<Node> nodes;
  auto track = [&](const fs::path &path) {
    struct stat st{};
    assert(lstat(path.c_str(), &st) == 0);
    nodes.emplace(st.st_dev, st.st_ino);
  };
  track(to);
  for (int n = 0; n < 5; ++n) {
    const auto name = "file-" + std::to_string(n);
    const auto parent = dir / ("parent-" + std::to_string(n));
    fs::create_directory(parent);
    sources.push_back(parent / name);
    paths.push_back(sources.back().string());
    Create(sources.back(), name);
    track(parent);
  }
  Job move{Action::Move, paths, to.string()};
  FreezeLocalJob(move, move.destination);
  const auto moveId = q.Enqueue(move);
  h->Finish(moveId);
  const auto report = q.Report(moveId);
  assert(report);
  for (const auto &from : sources) {
    ReadBack(to / from.filename(), from.filename().string());
    assert(!fs::exists(from));
    track(to / from.filename());
  }
  const bool canUndoMove = q.CanUndoFileAction();
  bool limited = false;
  int64 offeredStep = 0;
  const auto label = q.FileHistoryLabel(false, &limited, &offeredStep);
  assert(canUndoMove == (offeredStep > 0));
  const auto blocked = Create(dir / "blocked", "not renamed");
  const auto occupied = Create(dir / "occupied", "not overwritten");
  h->Rename(dir / "blocked", dir / "occupied", false);
  blocked.Verify(dir / "blocked");
  occupied.Verify(dir / "occupied");
  assert(q.CanUndoFileAction() == canUndoMove); // A refusal cannot make room by forgetting the old step.
  if (canUndoMove)
    h->Finish(q.EnqueueFileUndo(offeredStep));
  int restored = 0;
  for (const auto &from : sources) {
    const auto target = to / from.filename();
    assert(fs::exists(from) != fs::exists(target));
    auto current = fs::exists(from) ? from : target;
    ReadBack(current, from.filename().string());
    if (current == from)
      ++restored;
    track(current);
  }
  assert(!q.CanUndoFileAction());
  assert(limited == (restored > 0 && restored < int(sources.size())));
  if (limited)
    assert(label.find(std::to_string(restored) + " of 5 completed") != std::string::npos);
  if (restored < int(sources.size())) {
    const auto coverage = restored ? "Undo covers " + std::to_string(restored) + " of 5 completed entries"
                                   : "Undo unavailable for this job";
    assert(report->summary.find(coverage) != std::string::npos);
  }
  if (canUndoMove) {
    assert(restored > 0);
    h->Replay(true);
  }
  for (const auto &from : sources) {
    assert(!fs::exists(from));
    ReadBack(to / from.filename(), from.filename().string());
    track(to / from.filename());
  }
  // All available pins may now belong to earlier work. A newer successful
  // rename must still be offered ahead of it, not leave a stale top step.
  const auto recent = Create(dir / "recent", "newest action");
  h->Rename(dir / "recent", dir / "newest");
  if (offeredStep) {
    assert(!q.EnqueueFileUndo(offeredStep)); // An old confirmation cannot undo the newer job.
    recent.Verify(dir / "newest");
  }
  h->Replay(false);
  ReadBack(dir / "recent", recent.bytes);
  track(dir / "recent");
  assert(!fs::exists(dir / "newest") && OpenFixtureDescriptors(nodes) > 0);
  assert(h->Lock());
  h->Quit();
  assert(OpenFixtureDescriptors(nodes) == 0);
  pins.clear();
  assert(ReserveAllPins().size() == capacity);
  puts("PASS a full identity budget never blocks forward edits; bounded partial inverse; pins and descriptors released");
}
} // namespace

int main() {
  BApplication app("application/x-vnd.Listi-FileHistoryTest");
  BPath home;
  assert(find_directory(B_USER_DIRECTORY, &home) == B_OK);
  std::string pattern = (fs::path(home.Path()) / "Listi-file-history-XXXXXX").string();
  assert(mkdtemp(pattern.data()));
  const fs::path dir(pattern);
  auto h = new Harness;
  h->Show();
  TestDepth(*h, dir);
  TestConflicts(*h, dir);
  TestSameNodeEdit(*h, dir / "undo-edited", false);
  TestSameNodeEdit(*h, dir / "redo-edited", true);
  TestMove(*h, dir / "multi", false);
  TestMove(*h, dir / "partial", true);
  for (bool redo : {false, true})
    for (bool replaceSource : {false, true}) {
      const auto fixture = dir / (redo ? "redo" : "undo") / (replaceSource ? "source" : "target");
      TestReplacedParent(*h, fixture, redo, replaceSource);
    }
  TestCopyBranch(*h, dir / "copy-branch");
  TestBulkSwap(*h, dir);
  assert(h->Lock());
  h->Quit();
  TestPublicationRace(dir / "undo-at-publication", false);
  TestPublicationRace(dir / "redo-at-publication", true);
  TestPinLifetime(dir / "pin-budget");
  TestForwardReads(dir / "forward-reads");
  fs::remove_all(dir);
}
