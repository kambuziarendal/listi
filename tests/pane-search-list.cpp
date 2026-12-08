// SPDX-License-Identifier: MIT
#include "FileClipboard.h"
#include "FileDrop.h"
#include "Pane.h"
#include "Shelf.h"
#include "SearchWorker.h"
#include "WrappedLabel.h"
#include <MessageFilter.h>
#include <Application.h>
#include <ColumnListView.h>
#include <LayoutBuilder.h>
#include <Window.h>
#include <algorithm>
#include <atomic>
#include <cerrno>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <set>
#include <sys/stat.h>
#include <unistd.h>

namespace {
enum class Recheck { Off, IO, Replace, Vanish };
std::atomic<Recheck> fault{Recheck::Off};
std::atomic<int> lookups{0};
std::string targetPath, heldPath;
}

// FileSearch identifies the hit first; SearchWorker then checks the same path
// before creating a selectable row. Inject only at that second observation.
extern "C" int __real_lstat(const char *, struct stat *);
extern "C" int __wrap_lstat(const char *path, struct stat *st) {
  const auto mode = fault.load();
  if (mode != Recheck::Off && targetPath == path && ++lookups == 2) {
    if (mode == Recheck::IO) {
      errno = EIO;
      return -1;
    }
    if (rename(path, heldPath.c_str()) != 0)
      std::abort();
    if (mode == Recheck::Replace && !(std::ofstream(path) << "replacement"))
      std::abort();
  }
  return __real_lstat(path, st);
}

namespace {
class QueryReplies : public BMessageFilter {
public:
  int completed = 0;
  enum Mode { Healthy, Skipped, Limited, Error, Cancelled, DroppedBatch };
  BMessage currentBegin, begin, done;
  std::vector<BMessage> currentBatches, batches;
  QueryReplies() : BMessageFilter(B_ANY_DELIVERY, B_ANY_SOURCE) {}
  filter_result Filter(BMessage *message, BHandler **) override {
    if (message->what == Listi::kSearchBegin) {
      currentBegin = *message;
      currentBatches.clear();
    } else if (message->what == Listi::kSearchRows) {
      currentBatches.push_back(*message);
    } else if (message->what == Listi::kSearchDone) {
      ++completed;
      begin = currentBegin;
      batches.swap(currentBatches);
      done = *message;
    }
    return B_DISPATCH_MESSAGE;
  }
  // Replay on the locked pane. Never mutate live worker messages or expect
  // ten periodic volume scans to finish within the UI fixture's deadline.
  int Replay(Pane &pane, int64 revision, Mode mode, const std::string &omit) const {
    BMessage start(begin), finish(done);
    start.SetInt64("revision", revision);
    pane.MessageReceived(&start);
    int omitted = 0;
    for (const auto &batch : batches) {
      BMessage rows(batch);
      rows.SetInt64("revision", revision);
      BMessage hit;
      if (mode != Healthy) {
        for (int32 i = 0; rows.FindMessage("hit", i, &hit) == B_OK; ++i)
          if (hit.GetString("path", "") == omit) {
            rows.RemoveData("hit", i);
            ++omitted;
            break;
          }
      }
      if (rows.HasMessage("hit")) pane.MessageReceived(&rows);
    }
    finish.SetInt64("revision", revision);
    if (mode != DroppedBatch)
      finish.SetInt64("rowTotal", finish.GetInt64("rowTotal", 0) - omitted);
    finish.SetInt64("skipped", mode == Skipped ? 1 : 0);
    finish.SetBool("limited", mode == Limited);
    finish.SetBool("cancelled", mode == Cancelled);
    if (mode == Error) finish.SetString("error", "Fixture read failed.");
    pane.MessageReceived(&finish);
    return omitted;
  }
};
}

int main() {
  using namespace Listi;
  BApplication app("application/x-vnd.Listi-PaneSearchListTest");
  char temp[] = "/tmp/Listi-search-list-XXXXXX", resolved[PATH_MAX];
  if (!mkdtemp(temp) || !realpath(temp, resolved))
    return 2;
  std::string root(resolved), a = root + "/one", b = root + "/two";
  if (mkdir(a.c_str(), 0700) || mkdir(b.c_str(), 0700))
    return 2;
  const std::string prefix = "pane-" + root.substr(root.rfind('/') + 1);
  const std::string leaf = prefix + ".live", left = a + "/" + leaf, right = b + "/" + leaf;
  const std::string extra = a + "/" + prefix + "-extra.live";
  std::ofstream(left) << "first";
  std::ofstream(right) << "second";

  int failures = 0;
  auto check = [&](bool ok, const char *label) {
    std::cout << (ok ? "PASS " : "FAIL ") << label << std::endl;
    if (!ok) ++failures;
  };
  Preferences prefs;
  auto *pane = new Pane(0, prefs);
  auto *w = new BWindow(BRect(0, 0, 720, 480), "Search list", B_TITLED_WINDOW, 0);
  BLayoutBuilder::Group<>(w, B_VERTICAL).Add(pane);
  auto *replies = new QueryReplies();
  w->AddCommonFilter(replies);
  w->Show();
  w->Lock();
  auto await = [&](auto done, bigtime_t timeout = 10000000) {
    auto end = system_time() + timeout;
    while (!done() && system_time() < end) {
      w->Unlock();
      snooze(25000);
      w->Lock();
    }
    return done();
  };
  auto ready = [&] { return !pane->IsScanning() && pane->LocationValid(); };
  auto folder = [&] { return ready() && !pane->IsSearchList() && root == pane->Path(); };
  auto matches = [&](size_t n, bigtime_t timeout = 10000000) {
    return await([&] { return ready() && pane->IsSearchList() &&
                               pane->MatchPattern("*.live", false) == n; }, timeout);
  };
  pane->Navigate(root.c_str());
  check(await(folder), "physical folder opens");
  // Ordinary name search traverses the root volume. A nested volume is a
  // scope boundary, not a failed read that should discard the pane's rows.
  const std::string mountpoint = root + "/other-volume";
  if (mkdir(mountpoint.c_str(), 0700) || system(("mount -t ramfs " + mountpoint).c_str()))
    return 2;
  std::ofstream(mountpoint + "/" + leaf) << "out of scope";
  BMessage scoped(kOpenSearchList);
  SavedSearch{"Scoped documents", {root, prefix, false}, false}.WriteTo(scoped);
  pane->MessageReceived(&scoped);
  check(matches(2) && replies->done.GetInt64("skipped", -1) == 0,
        "Open as file list keeps in-scope files and excludes the mounted volume");
  pane->Navigate(root.c_str());
  check(await(folder), "return from volume-scoped search");
  if (system(("unmount " + mountpoint).c_str()) || rmdir(mountpoint.c_str()))
    return 2;
  SavedSearch paired{"Paired documents", {a, prefix}, false};
  paired.request.secondRoot = b;
  BMessage pairedList(kOpenSearchList);
  check(paired.WriteTo(pairedList), "encode both scopes for a named file list");
  pane->MessageReceived(&pairedList);
  check(matches(2) && pane->LocationLabel().find(b) != std::string::npos,
        "file list loads and displays both named scopes");
  pane->MatchPattern("*.live", true);
  const auto pairedIds = pane->SelectedLocalIdentities();
  check(pairedIds.size() == 2 && pairedIds.count(left) && pairedIds.count(right),
        "paired file-list results retain both original identities");
  const auto unavailable = b + "-temporarily-unavailable";
  check(rename(b.c_str(), unavailable.c_str()) == 0, "hide the second file-list scope");
  pane->Reload();
  check(await([&] { return !pane->IsScanning() && !pane->LocationValid(); }) &&
            pane->MatchPattern("*.live", false) == 2 && pane->SelectedLocalIdentities().empty(),
        "missing second scope keeps the cached rows stale and not actionable");
  check(rename(unavailable.c_str(), b.c_str()) == 0, "restore the second file-list scope");
  pane->Reload();
  check(matches(2), "complete retry makes the paired file list usable");
  pane->Navigate(root.c_str());
  check(await(folder), "return from paired file list");
  BMessage open(kOpenSearchList);
  SavedSearch saved{"Live documents", {root, "name==\"" + prefix + "*.live\"", true}, true};
  saved.WriteTo(open);
  pane->MessageReceived(&open);
  // The first volume-wide BFS query can require cold index reads. Live changes
  // already have a subscription and retain the shorter deadline.
  check(matches(2, 45000000), "real BFS query populates file pane with same-named originals");
  pane->MatchPattern("*.live", true);
  const auto ids = pane->SelectedLocalIdentities();
  check(ids.count(left) && ids.count(right) && ids.size() == 2,
        "both selected originals have their own frozen path and node");
  try {
    const auto items = ReadFileClipboard(MakeFileSelection(pane->Selected(), false, ids));
    Shelf shelf;
    shelf.Add(pane->Selected(), ids);
    check(items.size() == 2 && items[0].path != items[1].path &&
          shelf.Snapshot().entries.size() == 2, "native Copy and Shelf accept the original files");
  } catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    check(false, "copy and Shelf");
  }
  auto *files = dynamic_cast<BColumnListView *>(pane->FindView("files"));
  auto *originalFolder = files ? files->ColumnAt(3) : nullptr;
  if (originalFolder)
    files->SetSortColumn(originalFolder, false, false);
  auto folderSort = [&] {
    const auto sort = pane->Sorting();
    return sort.column == 3 && !sort.ascending;
  };
  check(originalFolder && folderSort(), "search Details can sort by Original folder descending");
  const auto selected = pane->CaptureNavigation();
  auto *status = static_cast<WrappedLabel *>(pane->FindView("status"));
  auto nextCompletion = [&] {
    const int before = replies->completed;
    return await([&] { return replies->completed > before; }, 12000000);
  };
  check(nextCompletion() && pane->Selected().size() == 2 &&
        pane->CaptureNavigation().focused == selected.focused &&
        pane->CaptureNavigation().scroll == selected.scroll,
        "identical healthy live results preserve selection, focus and scroll");
  int64 revision = std::max(replies->done.GetInt64("revision", 0), replies->currentBegin.GetInt64("revision", 0));
  for (auto partial : {QueryReplies::Skipped, QueryReplies::Limited, QueryReplies::Error,
                       QueryReplies::Cancelled, QueryReplies::DroppedBatch}) {
    check(replies->Replay(*pane, ++revision, partial, right) == 1 && status &&
              std::string(status->Text()).find("Stale search") == 0 &&
              pane->CaptureNavigation().selection == selected.selection &&
              pane->CaptureNavigation().focused == selected.focused &&
              pane->MatchPattern("*.live", false) == 2,
          "a partial refresh omitting a selected row keeps the verified snapshot and selection");
    bool refusedDrag = false;
    try { MakePaneFileDrag(pane->ExportModel()); }
    catch (const std::exception &) { refusedDrag = true; }
    check(refusedDrag && !pane->LocationValid() && pane->Selected().empty() &&
              pane->SelectedLocalIdentities().empty() && pane->SelectedPath().empty(),
          "stale rows cannot become clipboard, shelf, drag or file operation inputs");
    replies->Replay(*pane, ++revision, QueryReplies::Healthy, "");
    check(ready() && pane->Selected().size() == 2 &&
              pane->CaptureNavigation().focused == selected.focused && folderSort(),
          "a later complete refresh re-enables the same verified selection");
  }
  // End the synthetic sequence before checking genuine live revisions.
  pane->Reload();
  check(matches(2) && pane->Selected().size() == 2, "a fresh subscription starts after protocol replay");
  // This time the worker, not the UI filter, observes an incomplete scan.
  // No new request: the live subscription must survive the failure and later
  // establish absence, not merely recover when its old selection still exists.
  targetPath = right;
  lookups = 0;
  fault = Recheck::IO;
  const bool incompleteLive = await([&] {
    return lookups >= 2 && !pane->LocationValid() &&
           std::string(status->Text()).find("Stale search") == 0;
  }, 12000000);
  fault = Recheck::Off;
  if (!incompleteLive)
    std::cerr << "Live I/O fault: lookups=" << lookups.load() << ", completions=" << replies->completed
              << ", last revision=" << replies->done.GetInt64("revision", -1)
              << ", live=" << replies->done.GetBool("live", false) << ", status=" << status->Text() << '\n';
  check(incompleteLive && pane->CaptureNavigation().selection.count(right) &&
            pane->Selected().empty(), "worker I/O failure keeps B selected for display only");
  const auto retiredRight = b + "/old";
  check(rename(right.c_str(), retiredRight.c_str()) == 0 && matches(1) &&
            pane->Selected() == std::vector<std::string>{left},
        "a later complete live scan with only A retires B without a manual restart");
  check(rename(retiredRight.c_str(), right.c_str()) == 0 && matches(2),
        "restored original returns on the same subscription");
  pane->MatchPattern("*.live", true);
  const auto reselectedFocus = pane->CaptureNavigation().focused;
  const int beforeRefresh = replies->completed;
  pane->Reload();
  pane->Reload();
  check(await([&] { return ready() && replies->completed >= beforeRefresh + 2; }, 15000000) &&
            folderSort(), "manual reload preserves a pending refresh and sort");

  std::ofstream(extra) << "extra";
  check(matches(3) && pane->Selected().size() == 2 &&
        pane->CaptureNavigation().focused == reselectedFocus,
        "new live hit preserves multi-selection and focused original");
  check(folderSort(), "a changed live result retains descending Original folder sort");
  rename(left.c_str(), (a + "/old").c_str());
  check(matches(2) && pane->Selected() == std::vector<std::string>{right},
        "no-longer-matching original leaves without selecting its namesake");
  BMessage back(kBack), forward(kForward);
  pane->MessageReceived(&back);
  check(await(folder), "Back returns to physical folder");
  pane->MessageReceived(&forward);
  check(matches(2) && pane->Selected() == std::vector<std::string>{right},
        "Forward restarts exact search criteria and restores its original selection");
  std::ofstream(left) << "replacement";
  pane->Navigate(root.c_str());
  check(await(folder), "leave query before independent restoration");
  pane->RestoreNavigation(selected);
  check(matches(3) && pane->Selected() == std::vector<std::string>{right},
        "restored query rejects replacement at identical path");
  check(folderSort(), "restored search restores descending Original folder sort");
  pane->MessageReceived(&back);
  check(await(folder), "restored history has independent cursor and folder");
  saved.request.root = root + "/missing";
  BMessage missing(kOpenSearchList);
  saved.WriteTo(missing);
  pane->MessageReceived(&missing);
  check(await([&] { return !pane->IsScanning(); }) && !pane->LocationValid(),
        "unavailable scope is an error, not an empty successful search");
  // Keep the old inode alive while creating its namesake.
  const std::string original = root + "/original";
  std::ofstream(original) << "old";
  for (int i = 0; i < 80; ++i)
    std::ofstream(root + "/scroll-" + std::to_string(i)) << i;
  pane->Navigate(root.c_str());
  check(await(folder), "history fixture folder opens");
  auto scrolled = pane->CaptureNavigation();
  scrolled.scroll.y = 300;
  pane->RestoreNavigation(scrolled);
  check(await(folder) && pane->CaptureNavigation().scroll.y == 300,
        "fixture starts below the first screen");
  pane->MatchPattern("scroll-?", true);
  pane->Select(1);
  const auto beforeReload = pane->CaptureNavigation();
  pane->Reload();
  check(await(folder) && beforeReload.selection.size() > VisitPosition::SelectionLimit &&
            pane->CaptureNavigation().selection == beforeReload.selection &&
            pane->CaptureNavigation().focused == beforeReload.focused &&
            pane->CaptureNavigation().scroll == beforeReload.scroll,
        "Reload preserves the viewport, focus and selections larger than history's limit");
  pane->MatchPattern("original", true);
  auto before = pane->CaptureNavigation();
  pane->Navigate(a.c_str());
  check(await(ready), "child visit opens");
  rename(original.c_str(), (a + "/retained").c_str());
  std::ofstream(original) << "new";
  pane->MessageReceived(&back);
  check(await(folder) && pane->Selected().empty() &&
        pane->CaptureNavigation().scroll.y == before.scroll.y,
        "Back retains viewport but rejects same-path replacement");
  pane->MessageReceived(&forward);
  check(await(ready) && a == pane->Path(), "Forward reopens child");
  BMessage up(kParent);
  pane->MessageReceived(&up);
  check(await(folder) && pane->Selected() == std::vector<std::string>{a} &&
        pane->CaptureNavigation().focused == a, "Up selects the child folder");
  const std::string scope = root + "/recheck";
  check(mkdir(scope.c_str(), 0700) == 0, "create independent recheck fixture");
  const auto firstHit = scope + "/row-1", lastHit = scope + "/row-3";
  targetPath = scope + "/row-2";
  heldPath = root + "/held-original";
  for (const auto &path : {firstHit, targetPath, lastHit})
    std::ofstream(path) << path;
  SavedSearch recheck{"Recheck", {scope, "row-"}, false};
  BMessage recheckRequest(kOpenSearchList);
  recheck.WriteTo(recheckRequest);
  pane->MessageReceived(&recheckRequest);
  auto rowCount = [&](size_t count) {
    return await([&] { return ready() && pane->IsSearchList() &&
                              pane->MatchPattern("row-?", false) == count; });
  };
  check(rowCount(3), "control shows three verified hits");
  for (auto mode : {Recheck::IO, Recheck::Replace, Recheck::Vanish}) {
    lookups = 0;
    fault = mode;
    pane->Reload();
    if (mode == Recheck::IO) {
      check(await([&] { return !pane->IsScanning(); }) && !pane->LocationValid() &&
                lookups >= 2 && pane->MatchPattern("row-?", false) == 3 &&
                pane->SelectedLocalIdentities().empty() &&
                std::string(status->Text()).find("Stale search") == 0,
            "I/O loss on manual reload preserves the last complete snapshot as stale");
    } else {
      check(rowCount(2) && lookups >= 2, "vanished or replaced entry no longer matches");
      pane->MatchPattern("row-?", true);
      const auto remaining = pane->SelectedLocalIdentities();
      check(remaining.size() == 2 && remaining.count(firstHit) && remaining.count(lastHit),
            "replacement never enters the file selection");
      check(rename(heldPath.c_str(), targetPath.c_str()) == 0, "restore original for retry");
    }
    fault = Recheck::Off;
    pane->Reload();
    check(rowCount(3), "retry restores all three verified hits");
  }
  lookups = 0;
  fault = Recheck::IO;
  pane->MessageReceived(&recheckRequest);
  check(await([&] { return !pane->IsScanning(); }) && !pane->LocationValid() &&
            std::string(status->Text()).find("Incomplete search") == 0 &&
            pane->MatchPattern("row-?", false) == 0 && pane->Selected().empty(),
        "a new incomplete query cannot borrow the last query's snapshot");
  fault = Recheck::Off;
  for (const auto &path : {firstHit, targetPath, lastHit})
    unlink(path.c_str());
  rmdir(scope.c_str());
  w->Quit();
  unlink(original.c_str());
  unlink((a + "/retained").c_str());
  for (int i = 0; i < 80; ++i)
    unlink((root + "/scroll-" + std::to_string(i)).c_str());
  for (const auto &path : {left, right, extra, a + "/old"}) unlink(path.c_str());
  rmdir(a.c_str());
  rmdir(b.c_str());
  rmdir(root.c_str());
  return failures != 0;
}
