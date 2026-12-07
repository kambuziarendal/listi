// SPDX-License-Identifier: MIT
#include "FolderSize.h"
#include <cerrno>
#include <cstring>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <fcntl.h>
#include <iostream>
#include <stdexcept>
#include <unistd.h>
#ifdef __HAIKU__
#include "Common.h"
#include "MainWindow.h"
#include "PanelTools.h"
#include "Pane.h"
#include <Application.h>
#include <ColumnTypes.h>
#include <Button.h>
#include <MenuBar.h>
#include <MenuItem.h>
#include <StringView.h>
#include <TextView.h>
#include <Window.h>
#endif

namespace {
std::atomic_bool injectFaults{false}, simulateHardLink{false};
std::atomic_bool holdLookup{false}, lookupReached{false};
std::string moveAncestor;
std::atomic_bool *cancelAtLookup = nullptr;
}

extern "C" int __real_fstatat(int, const char *, struct stat *, int);
extern "C" int __wrap_fstatat(int fd, const char *name, struct stat *st, int flags) {
  if (std::strcmp(name, "listi-size-two") == 0) {
    if (cancelAtLookup)
      cancelAtLookup->store(true);
    if (holdLookup.load()) {
      lookupReached.store(true);
      for (int i = 0; i < 500 && holdLookup.load(); ++i)
        usleep(10000);
    }
    if (!moveAncestor.empty()) {
      const auto moved = moveAncestor + "-moved";
      if (rename(moveAncestor.c_str(), moved.c_str()) != 0)
        std::abort();
      moveAncestor.clear();
    }
  }
  if (simulateHardLink && std::strcmp(name, "listi-size-hard") == 0)
    return __real_fstatat(fd, "listi-size-two", st, flags);
  if (simulateHardLink && std::strcmp(name, "listi-size-cross") == 0)
    return __real_fstatat(fd, "../nested/listi-size-two", st, flags);
  const int status = __real_fstatat(fd, name, st, flags);
  if (status == 0 && injectFaults) {
    if (std::strcmp(name, "listi-size-volume") == 0)
      ++st->st_dev;
    if (std::strncmp(name, "listi-size-unreadable", sizeof("listi-size-unreadable") - 1) == 0) {
      errno = EIO;
      return -1;
    }
  }
  return status;
}

namespace {
void Check(bool condition, const char *description) {
  if (!condition)
    throw std::runtime_error(description);
  std::cout << "PASS " << description << std::endl;
}

struct Fixture {
  std::string base, parent, folder;
  struct stat identity {};
  Fixture() {
#ifdef __HAIKU__
    char pattern[] = "/boot/home/listi-size-XXXXXX";
#else
    char pattern[] = "/tmp/listi-size-XXXXXX";
#endif
    if (!mkdtemp(pattern))
      throw std::runtime_error("create disposable folder-size fixture");
    base = pattern;
    parent = base + "/parent";
    folder = parent + "/folder";
  }
  ~Fixture() {
    std::error_code ignored;
    std::filesystem::remove_all(base, ignored);
  }
  void Build() {
    // Create the later sibling first; credit must not depend on readdir order.
    std::filesystem::create_directories(folder + "/smaller");
    std::ofstream(folder + "/smaller/three") << "123";
    std::filesystem::create_directories(folder + "/nested/empty");
    std::ofstream(folder + "/one") << "12345";
    const auto first = folder + "/nested/listi-size-two";
    const auto alias = folder + "/nested/listi-size-hard";
    std::ofstream(first) << "1234567";
    if (link(first.c_str(), alias.c_str()) != 0) {
#ifdef __HAIKU__
      // BFS has no hard links. Simulate the duplicate stat identity on that
      // filesystem; the portable case exercises real hard links.
      std::ofstream(alias) << "1234567";
      simulateHardLink = true;
#else
      throw std::runtime_error("create real hard-link fixture");
#endif
    }
    const auto cross = folder + "/smaller/listi-size-cross";
    if (simulateHardLink)
      std::ofstream(cross) << "1234567";
    else
      Check(link(first.c_str(), cross.c_str()) == 0,
            "create a hard link spanning immediate siblings");
    Check(symlink("nested", (folder + "/directory-link").c_str()) == 0,
          "create directory symlink fixture");
    Check(symlink("missing", (folder + "/dangling-link").c_str()) == 0,
          "create dangling symlink fixture");
    const auto now = time(nullptr);
    auto date = [&](const std::string &path, int days) {
      timespec times[2]{{now, 0}, {now - days * 86400, 0}};
      Check(utimensat(AT_FDCWD, path.c_str(), times, 0) == 0, "set fixture modification date");
    };
    date(first, 1);
    date(folder + "/one", 400);
    date(folder + "/smaller/three", 30);
    Check(lstat(folder.c_str(), &identity) == 0, "pin inspected fixture identity");
  }
  void AddOmissions() {
    std::filesystem::create_directory(folder + "/smaller/listi-size-volume");
    std::ofstream(folder + "/smaller/listi-size-volume/not-counted") << "separate volume";
    std::ofstream(folder + "/nested/listi-size-unreadable") << "not read";
  }
};
}

#ifdef __HAIKU__
namespace {
template <class F> bool Await(F condition) {
  const auto deadline = system_time() + 6000000;
  do {
    if (condition())
      return true;
    snooze(10000);
  } while (system_time() < deadline);
  return false;
}

BButton *FindButton(BView &view, const char *label) {
  auto *button = dynamic_cast<BButton *>(&view);
  if (button && std::strcmp(button->Label(), label) == 0)
    return button;
  for (int32 i = 0; i < view.CountChildren(); ++i)
    if (auto *found = FindButton(*view.ChildAt(i), label))
      return found;
  return nullptr;
}

bool Click(BWindow &window, const char *label) {
  if (!window.Lock())
    return false;
  bool clicked = false;
  for (int32 i = 0; i < window.CountChildren(); ++i)
    if (auto *button = FindButton(*window.ChildAt(i), label)) {
      clicked = !button->IsHidden() && button->IsEnabled() &&
                button->Invoke() == B_OK;
      break;
    }
  window.Unlock();
  return clicked;
}

bool Shows(BWindow &window, const char *view, const char *text) {
  if (!window.Lock())
    return false;
  auto *value = dynamic_cast<BStringView *>(window.FindView(view));
  const bool found = value && !value->IsHidden() && std::strstr(value->Text(), text);
  window.Unlock();
  return found;
}

bool ShowsBreakdown(BWindow &window, bool partial) {
  if (!window.Lock())
    return false;
  auto *view = dynamic_cast<BTextView *>(window.FindView("folder size breakdown"));
  bool correct = false;
  if (view && !view->IsHidden()) {
    const std::string text = view->Text();
    const auto explanation = text.find("Shared file bytes go to the first entry by name");
    const auto large = text.find(partial ? "7 B  nested/  [partial] [1 errors]"
                                         : "7 B  nested/ [1 duplicate hard links skipped]");
    const auto file = text.find("5 B  one\n");
    const auto small = text.find(partial ? "3 B  smaller/  [partial] [1 other-volume omitted]"
                                         : "3 B  smaller/ [1 duplicate hard links skipped]");
    const std::string heading = "Logical bytes by modification age at scan start";
    const bool ages = text.find(partial ? "Partial: " + heading : heading) != std::string::npos &&
        text.find("Under 30 days: 1 file, 7 B  [#####.....]") != std::string::npos &&
        text.find("30 to under 365 days: 1 file, 3 B  [##........]") != std::string::npos &&
        text.find("365 days or more: 1 file, 5 B  [###.......]") != std::string::npos &&
        text.find("Unknown date: 0 files, 0 B") != std::string::npos;
    correct = ages && explanation < large && large < file && file < small &&
              small != std::string::npos;
  }
  window.Unlock();
  return correct;
}

bool ShowsOmissionPaths(BWindow &window, const Fixture &fixture) {
  if (!window.Lock())
    return false;
  auto *details = dynamic_cast<BTextView *>(window.FindView("folder size omissions"));
  const std::string volume = fixture.folder + "/smaller/listi-size-volume: Other device or mounted volume";
  const std::string failure = fixture.folder + "/nested/listi-size-unreadable: " + strerror(EIO);
  const bool both = details && !details->IsHidden() &&
                    std::strstr(details->Text(), volume.c_str()) &&
                    std::strstr(details->Text(), failure.c_str());
  window.Unlock();
  return both;
}

void CheckDetailsNavigation(Fixture &fixture) {
  auto *browser = CreateMainWindow(Preferences{}, BMessenger{}, {}, false, {}, false);
  auto &pane = static_cast<Listi::PanelTools *>(browser->FindView("first panel tools"))->Files();
  pane.Navigate(fixture.folder.c_str());
  browser->Show();
  auto ready = [&](const std::string &path) {
    return Await([&] {
      if (!browser->Lock()) return false;
      const bool loaded = !pane.IsScanning() && path == pane.Path();
      browser->Unlock();
      return loaded;
    });
  };
  Check(ready(fixture.folder), "load Details folder for held scan");
  Check(browser->Lock(), "start calculating totals with a busy reader");
  BMessage details(kGridMode);
  details.AddInt32("mode", 0);
  pane.MessageReceived(&details);
  browser->Unlock();
  Check(ready(fixture.folder), "Details ready before calculation");
  holdLookup.store(true);
  lookupReached.store(false);
  Check(browser->Lock(), "request held totals");
  pane.CalculateFolderTotals(fixture.identity);
  browser->Unlock();
  Check(Await([] { return lookupReached.load(); }), "logical totals run outside the UI thread");
  const auto empty = fixture.folder + "/nested/empty";
  Check(browser->Lock(), "navigate away during calculation");
  pane.Navigate(empty.c_str());
  browser->Unlock();
  Check(ready(empty), "a held scan does not block navigation to another folder");
  // Complete a new request before the old reader returns.
  struct stat identity{};
  Check(lstat(empty.c_str(), &identity) == 0 && browser->Lock(), "calculate new listing independently");
  pane.CalculateFolderTotals(identity);
  browser->Unlock();
  Check(Await([&] {
    if (!browser->Lock()) return false;
    const bool sorted = pane.Sorting().column == kFolderTotalColumn;
    browser->Unlock();
    return sorted;
  }), "new listing can complete and sort without waiting for the older scan");
  holdLookup.store(false);
  Check(browser->Lock(), "leave measured listing");
  pane.Navigate(fixture.folder.c_str());
  browser->Unlock();
  Check(ready(fixture.folder) && browser->Lock(), "return to first listing without calculating");
  auto *list = static_cast<BColumnListView *>(pane.FindView("files"));
  bool hasTotals = false;
  for (int32 i = 0; i < list->CountColumns(); ++i) {
    BString title;
    list->ColumnAt(i)->GetColumnName(&title);
    hasTotals |= title == "Folder total (B)";
  }
  Check(!hasTotals, "neither cancelled totals nor new-folder totals leak into the returned view");
  browser->Quit();
}

void CheckProperties(BApplication &app, Fixture &fixture, bool empty) {
  const auto parent = empty ? fixture.folder + "/nested" : fixture.parent;
  const std::string name = empty ? "empty" : "folder";
  const auto selectedPath = parent + "/" + name;
  auto *browser = CreateMainWindow(Preferences{}, BMessenger{}, {}, false, {}, false);
  BMessage layout(kWorkspace);
  layout.AddInt32("workspace", int32(Workspace::tviskipt));
  browser->MessageReceived(&layout);
  auto &pane = static_cast<Listi::PanelTools *>(browser->FindView("first panel tools"))->Files();
  pane.Navigate(parent.c_str());
  browser->Show();
  Check(Await([&] {
          if (!browser->Lock())
            return false;
          const bool loaded = !pane.IsScanning() && parent == pane.Path();
          if (loaded) {
            pane.Activate();
            pane.MatchPattern(name.c_str(), true);
          }
          const bool selected = loaded && pane.SelectedFolder() == selectedPath;
          browser->Unlock();
          return selected;
        }), "select the folder row in the main window");
  Check(Await([&] {
          if (!browser->Lock())
            return false;
          auto *menu = static_cast<BMenuBar *>(browser->FindView("menu"));
          auto *files = menu->FindItem("Files");
          auto *action = files && files->Submenu() ? files->Submenu()->FindItem(kProperties) : nullptr;
          const bool invoked = action && action->IsEnabled() &&
                               static_cast<BInvoker *>(action)->Invoke() == B_OK;
          browser->Unlock();
          return invoked;
        }), "invoke Files > Properties for the selected folder");
  BWindow *window = nullptr;
  Check(Await([&] {
          for (int32 i = 0; i < app.CountWindows(); ++i) {
            auto *candidate = app.WindowAt(i);
            if (candidate && std::string(candidate->Title()) == "Listi: Properties") {
              window = candidate;
              return true;
            }
          }
          return false;
        }), "open the actual native Properties window");
  Check(Await([&] { return Shows(*window, "folder size total", "not counted"); }),
        "folder properties offers an on-demand logical size, not an automatic scan");
  Check(Shows(*window, "folder name", name.c_str()) &&
            Shows(*window, "property path", selectedPath.c_str()) &&
            Shows(*window, "folder created", "Created:") &&
            Shows(*window, "folder modified", "Modified:") &&
            !Click(*window, "New attribute") && Click(*window, "Advanced details…") &&
            Await([&] { return Click(*window, "Hide advanced details"); }),
        "folder overview separates metadata editing from ordinary browsing");
  Check(Await([&] { return Click(*window, "Calculate folder size"); }),
        "start folder scan through its real button");
  if (empty) {
    Check(Await([&] { return Shows(*window, "folder size total", "Empty folder"); }) &&
              Shows(*window, "folder size counts", "0 files · 0 subfolders") &&
              !Shows(*window, "folder size exclusions", ""),
          "completed scan of an empty folder is explicitly labelled");
    Check(window->Lock(), "close empty folder overview");
    window->Quit();
    Check(browser->Lock(), "close empty folder browser");
    browser->Quit();
    return;
  }
  Check(Await([&] { return Shows(*window, "folder size total",
                                 "Contents: 15"); }) &&
        Shows(*window, "folder size counts", "3 files · 3 subfolders") &&
        !Shows(*window, "folder size total", "logical bytes"),
        "shows the known logical total in Properties");
  Check(Shows(*window, "folder size exclusions", "Some entries were not counted"),
        "shows duplicate and symlink exclusions in Properties");
  Check(Click(*window, "Show breakdown") &&
            Await([&] { return ShowsBreakdown(*window, false); }),
        "GUI: 7 recent, 3 intermediate and 5 old logical bytes sum to 15; existing entry order and link attribution retained");

  fixture.AddOmissions();
  injectFaults.store(true);
  Check(Click(*window, "Calculate folder size"), "rerun on demand");
  Check(Await([&] { return Shows(*window, "folder size total",
                                 "Partial: 15"); }) &&
        Shows(*window, "folder size exclusions", "Some entries were not counted"),
        "shows a partial known total with the simulated volume and read failure omitted");
  Check(Click(*window, "Show breakdown") &&
            Await([&] { return ShowsBreakdown(*window, true); }),
        "marks each affected subfolder partial without changing the known byte totals");
  Check(Click(*window, "Show omissions") &&
            Await([&] { return ShowsOmissionPaths(*window, fixture); }),
        "shows both affected paths and their reasons in the omission list");
  injectFaults.store(false);

  lookupReached.store(false);
  holdLookup.store(true);
  Check(Click(*window, "Calculate folder size") &&
        Await([] { return lookupReached.load(); }),
        "folder scan runs off the window thread");
  const bool cancelled = Click(*window, "Cancel scan") &&
      Await([&] { return Shows(*window, "folder size total", "Cancelling"); });
  holdLookup.store(false);
  Check(cancelled && Await([&] { return Shows(*window, "folder size total", "(cancelled)"); }),
        "cancel leaves an explicitly partial result in Properties");

  lookupReached.store(false);
  holdLookup.store(true);
  Check(Click(*window, "Calculate folder size") &&
            Await([] { return lookupReached.load(); }),
        "start another scan before refreshing Properties");
  const bool refreshed = Click(*window, "Refresh") &&
      Await([&] { return Shows(*window, "folder size total", "not counted"); });
  holdLookup.store(false);
  // With fault injection off, the previously omitted fixture files count too.
  Check(refreshed && Await([&] { return Click(*window, "Calculate folder size"); }) &&
            Await([&] { return Shows(*window, "folder size total",
                                   "Contents: 38"); }),
        "refresh discards the older scan and a fresh scan can complete");

  const auto renamed = fixture.parent + "/renamed";
  Check(rename(fixture.folder.c_str(), renamed.c_str()) == 0 &&
            mkdir(fixture.folder.c_str(), 0700) == 0,
        "replace the folder while Properties still holds the old identity");
  std::ofstream(fixture.folder + "/replacement") << "must not be read";
  Check(Click(*window, "Calculate folder size") &&
            Await([&] { return Shows(*window, "folder size total", "Partial: 0"); }) &&
            !Click(*window, "Show breakdown"),
        "rescan does not expose the replacement or previous breakdown");
  Check(unlink((fixture.folder + "/replacement").c_str()) == 0 &&
            rmdir(fixture.folder.c_str()) == 0 &&
            rename(renamed.c_str(), fixture.folder.c_str()) == 0,
        "restore the fixture after the stale-path test");
  Check(Click(*window, "Calculate folder size") &&
            Await([&] { return Shows(*window, "folder size total",
                                   "Contents: 38"); }),
        "a subsequent ordinary scan still works");
  Check(window->Lock(), "close Properties after its worker completes");
  window->Quit();
  Check(browser->Lock(), "close the main window fixture");
  browser->Quit();
}
}
#endif

int main() {
#ifdef __HAIKU__
  BApplication app("application/x-vnd.Listi-FolderSizeTest");
#endif
  try {
    const time_t anchor = 1800000000;
    Listi::ModificationAges ages;
    ages.Count({anchor - 30 * 86400 + 1, 0}, {anchor, 0}, 1);
    ages.Count({anchor - 30 * 86400, 0}, {anchor, 0}, 2);
    ages.Count({anchor - 365 * 86400 + 1, 0}, {anchor, 0}, 4);
    ages.Count({anchor - 365 * 86400, 0}, {anchor, 0}, 8);
    ages.Count({anchor + 1, 0}, {anchor, 0}, 16);
    ages.Count({}, {anchor, 0}, 32);
    ages.Count({anchor, -1}, {anchor, 0}, 64);
    Check(ages.bands[0].bytes == 1 && ages.bands[1].bytes == 6 &&
          ages.bands[2].bytes == 8 && ages.bands[3].bytes == 16 &&
          ages.bands[4].files == 2 && ages.bands[4].bytes == 96,
          "exact 30/365-day boundaries, future timestamps and unknown dates are distinct");
    Fixture fixture;
    fixture.Build();
    std::atomic_bool stop{false};
    auto result = Listi::MeasureFolderSize(fixture.folder, fixture.identity, stop);
    Check(!result.Partial() && result.bytes == 15 && result.files == 3 && result.folders == 3 &&
              result.duplicateLinks == 2 && result.symlinks == 2,
          "count regular contents across nested and empty folders, once per hard link identity");
    uint64_t bandFiles = 0, bandBytes = 0;
    for (const auto &band : result.ages.bands) {
      bandFiles += band.files;
      bandBytes += band.bytes;
    }
    Check(bandFiles == result.files && bandBytes == result.bytes &&
          result.ages.bands[0].bytes == 7 && result.ages.bands[1].bytes == 3 &&
          result.ages.bands[2].bytes == 5, "mtime bands reconcile to the same unique regular files and bytes");
    const auto &entries = result.entries;
    Check(entries.size() >= 3 && entries[0].name == "nested" && entries[0].subtreeBytes == 7 &&
              entries[2].name == "smaller" && entries[2].subtreeBytes == 10 &&
              entries[0].node != entries[2].node && entries[0].device == fixture.identity.st_dev,
          "folder totals count shared data once per subtree, independently of parent allocation");
    Check(entries.size() == 5 && entries[0].name == "nested" && entries[0].directory &&
              entries[0].bytes == 7 && entries[0].duplicateLinks == 1 &&
              entries[1].name == "one" && !entries[1].directory && entries[1].bytes == 5 &&
              entries[2].name == "smaller" && entries[2].directory &&
              entries[2].bytes == 3 && entries[2].duplicateLinks == 1 &&
              entries[3].name == "dangling-link" && entries[3].symlinks == 1 &&
              entries[4].name == "directory-link" && entries[4].symlinks == 1 &&
              entries[0].bytes + entries[1].bytes + entries[2].bytes == result.bytes,
          "sort immediate entries by known bytes and name, and credit cross-sibling links once");

    cancelAtLookup = &stop;
    result = Listi::MeasureFolderSize(fixture.folder, fixture.identity, stop);
    cancelAtLookup = nullptr;
    stop.store(false);
    Check(result.Partial() && result.cancelled && result.entries.size() == 3 &&
              result.entries[0].name == "nested" && result.entries[0].cancelled &&
              result.entries[0].bytes == result.bytes,
          "cancellation marks the active folder and omits unvisited siblings");
    const auto empty = fixture.folder + "/nested/empty";
    struct stat emptyStat {};
    Check(lstat(empty.c_str(), &emptyStat) == 0, "inspect empty folder identity");
    result = Listi::MeasureFolderSize(empty, emptyStat, stop);
    Check(!result.Partial() && result.bytes == 0 && result.files == 0 && result.folders == 0 && result.entries.empty(),
          "an empty folder is complete with zero bytes");
    result = Listi::MeasureFolderSize(fixture.folder + "/directory-link", fixture.identity, stop);
    Check(result.Partial() && result.bytes == 0, "never follow even a selected directory symlink");

#ifdef __HAIKU__
    CheckDetailsNavigation(fixture);
    CheckProperties(app, fixture, true);
    CheckProperties(app, fixture, false);
#else
    fixture.AddOmissions();
#endif
    injectFaults.store(true);
    result = Listi::MeasureFolderSize(fixture.folder, fixture.identity, stop);
    Check(result.Partial() && result.bytes == 15 && result.otherVolumes == 1 &&
              result.errors == 1 && result.omissions.size() == 2 &&
              result.omissions[0].path != result.omissions[1].path,
          "omit a simulated other volume and failed metadata lookup, retaining known bytes");
    Check(result.entries.size() == 5 &&
              result.entries[0].name == "nested" && result.entries[0].Partial() &&
              result.entries[0].errors == 1 && result.entries[0].bytes == 7 &&
              result.entries[1].name == "one" && !result.entries[1].Partial() &&
              result.entries[2].name == "smaller" && result.entries[2].Partial() &&
              result.entries[2].otherVolumes == 1 && result.entries[2].bytes == 3,
          "attach nested omissions to the affected immediate entries only");

    for (int i = 0; i < 15; ++i)
      std::ofstream(fixture.folder + "/nested/listi-size-unreadable-" + std::to_string(i));
    result = Listi::MeasureFolderSize(fixture.folder, fixture.identity, stop);
    Check(result.errors == 16 && result.otherVolumes == 1 &&
              result.omissionsLimited && result.omissions.size() == 12,
          "keep counting omissions after the distinct examples reach their limit");
    for (int i = 0; i < 15; ++i)
      std::filesystem::remove(fixture.folder + "/nested/listi-size-unreadable-" + std::to_string(i));

    const auto renamed = fixture.parent + "/renamed";
    Check(rename(fixture.folder.c_str(), renamed.c_str()) == 0 &&
              mkdir(fixture.folder.c_str(), 0700) == 0,
          "replace the chosen folder after inspection");
    result = Listi::MeasureFolderSize(fixture.folder, fixture.identity, stop);
    Check(result.Partial() && result.bytes == 0 && result.entries.empty(),
          "a replacement root is not scanned");
    Check(rmdir(fixture.folder.c_str()) == 0 &&
              rename(renamed.c_str(), fixture.folder.c_str()) == 0,
          "restore disposable fixture root");

    injectFaults.store(false);
    std::filesystem::remove_all(fixture.folder + "/smaller/listi-size-volume");
    std::filesystem::remove(fixture.folder + "/nested/listi-size-unreadable");
    moveAncestor = fixture.parent;
    result = Listi::MeasureFolderSize(fixture.folder, fixture.identity, stop);
    Check(result.Partial() && result.rootChanged && result.bytes == 15 &&
              result.omissions.size() == 1 && result.omissions[0].path == fixture.parent &&
              result.omissions[0].reason == "Folder or its mount changed during the scan",
          "detect a removed ancestor binding after counting only the pinned folder");
    return 0;
  } catch (const std::exception &error) {
    std::cerr << "FAIL: " << error.what() << std::endl;
    return 1;
  }
}
