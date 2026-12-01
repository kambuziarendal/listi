// SPDX-License-Identifier: MIT
#include "FolderSize.h"
#include <cerrno>
#include <cstring>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <unistd.h>
#ifdef __HAIKU__
#include "Common.h"
#include "MainWindow.h"
#include "PanelTools.h"
#include "Pane.h"
#include <Application.h>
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
}

extern "C" int __real_fstatat(int, const char *, struct stat *, int);
extern "C" int __wrap_fstatat(int fd, const char *name, struct stat *st, int flags) {
  if (std::strcmp(name, "listi-size-two") == 0) {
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
    Check(symlink("nested", (folder + "/directory-link").c_str()) == 0,
          "create directory symlink fixture");
    Check(symlink("missing", (folder + "/dangling-link").c_str()) == 0,
          "create dangling symlink fixture");
    Check(lstat(folder.c_str(), &identity) == 0, "pin inspected fixture identity");
  }
  void AddOmissions() {
    std::filesystem::create_directory(folder + "/listi-size-volume");
    std::ofstream(folder + "/listi-size-volume/not-counted") << "separate volume";
    std::ofstream(folder + "/listi-size-unreadable") << "not read";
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

bool ShowsOmissionPaths(BWindow &window, const Fixture &fixture) {
  if (!window.Lock())
    return false;
  auto *details = dynamic_cast<BTextView *>(window.FindView("folder size omissions"));
  const std::string volume = fixture.folder + "/listi-size-volume: Other device or mounted volume";
  const std::string failure = fixture.folder + "/listi-size-unreadable: " + strerror(EIO);
  const bool both = details && !details->IsHidden() &&
                    std::strstr(details->Text(), volume.c_str()) &&
                    std::strstr(details->Text(), failure.c_str());
  window.Unlock();
  return both;
}

void CheckProperties(BApplication &app, Fixture &fixture) {
  auto *browser = CreateMainWindow(Preferences{}, BMessenger{}, {}, false, {}, false);
  BMessage layout(kWorkspace);
  layout.AddInt32("workspace", int32(Workspace::tviskipt));
  browser->MessageReceived(&layout);
  auto &pane = static_cast<Listi::PanelTools *>(browser->FindView("first panel tools"))->Files();
  pane.Navigate(fixture.parent.c_str());
  browser->Show();
  Check(Await([&] {
          if (!browser->Lock())
            return false;
          const bool loaded = !pane.IsScanning() && fixture.parent == pane.Path();
          if (loaded) {
            pane.Activate();
            pane.MatchPattern("folder", true);
          }
          const bool selected = loaded && pane.SelectedFolder() == fixture.folder;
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
  Check(Await([&] { return Shows(*window, "folder size total", "not disk space"); }),
        "folder properties offers an on-demand logical size, not an automatic scan");
  Check(Await([&] { return Click(*window, "Calculate folder size"); }),
        "start folder scan through its real button");
  Check(Await([&] { return Shows(*window, "folder size total",
                                 "12 logical bytes in 2 regular files"); }) &&
        !Shows(*window, "folder size total", "Partial:"),
        "shows the known logical total in Properties");
  Check(Shows(*window, "folder size exclusions", "1 duplicate hard links, 2 symbolic links"),
        "shows duplicate and symlink exclusions in Properties");

  fixture.AddOmissions();
  injectFaults.store(true);
  Check(Click(*window, "Calculate folder size"), "rerun on demand");
  Check(Await([&] { return Shows(*window, "folder size total",
                                 "Partial: 12 logical bytes in 2 regular files"); }) &&
        Shows(*window, "folder size exclusions", "1 other-volume entries, 1 errors"),
        "shows a partial known total with the simulated volume and read failure omitted");
  Check(Click(*window, "Show omissions") &&
            Await([&] { return ShowsOmissionPaths(*window, fixture); }),
        "shows both affected paths and their reasons in the omission list");
  injectFaults.store(false);

  holdLookup.store(true);
  Check(Click(*window, "Calculate folder size") &&
        Await([] { return lookupReached.load(); }),
        "folder scan runs off the window thread");
  const bool cancelled = Click(*window, "Cancel scan") &&
      Await([&] { return Shows(*window, "folder size total", "Cancelling"); });
  holdLookup.store(false);
  Check(cancelled && Await([&] { return Shows(*window, "folder size total", "(cancelled)"); }),
        "cancel leaves an explicitly partial result in Properties");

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
    Fixture fixture;
    fixture.Build();
    std::atomic_bool stop{false};
    auto result = Listi::MeasureFolderSize(fixture.folder, fixture.identity, stop);
    Check(!result.Partial() && result.bytes == 12 && result.files == 2 &&
              result.duplicateLinks == 1 && result.symlinks == 2,
          "count regular contents across nested and empty folders, once per hard link identity");
    const auto empty = fixture.folder + "/nested/empty";
    struct stat emptyStat {};
    Check(lstat(empty.c_str(), &emptyStat) == 0, "inspect empty folder identity");
    result = Listi::MeasureFolderSize(empty, emptyStat, stop);
    Check(!result.Partial() && result.bytes == 0 && result.files == 0,
          "an empty folder is complete with zero bytes");
    result = Listi::MeasureFolderSize(fixture.folder + "/directory-link", fixture.identity, stop);
    Check(result.Partial() && result.bytes == 0, "never follow even a selected directory symlink");

#ifdef __HAIKU__
    CheckProperties(app, fixture);
#else
    fixture.AddOmissions();
#endif
    injectFaults.store(true);
    result = Listi::MeasureFolderSize(fixture.folder, fixture.identity, stop);
    Check(result.Partial() && result.bytes == 12 && result.otherVolumes == 1 &&
              result.errors == 1 && result.omissions.size() == 2 &&
              result.omissions[0].path != result.omissions[1].path,
          "omit a simulated other volume and failed metadata lookup, retaining known bytes");

    for (int i = 0; i < 15; ++i)
      std::ofstream(fixture.folder + "/listi-size-unreadable-" + std::to_string(i));
    result = Listi::MeasureFolderSize(fixture.folder, fixture.identity, stop);
    Check(result.errors == 16 && result.otherVolumes == 1 &&
              result.omissionsLimited && result.omissions.size() == 12,
          "keep counting omissions after the distinct examples reach their limit");
    for (int i = 0; i < 15; ++i)
      std::filesystem::remove(fixture.folder + "/listi-size-unreadable-" + std::to_string(i));

    const auto renamed = fixture.parent + "/renamed";
    Check(rename(fixture.folder.c_str(), renamed.c_str()) == 0 &&
              mkdir(fixture.folder.c_str(), 0700) == 0,
          "replace the chosen folder after inspection");
    result = Listi::MeasureFolderSize(fixture.folder, fixture.identity, stop);
    Check(result.Partial() && result.bytes == 0, "a replacement root is not scanned");
    Check(rmdir(fixture.folder.c_str()) == 0 &&
              rename(renamed.c_str(), fixture.folder.c_str()) == 0,
          "restore disposable fixture root");

    injectFaults.store(false);
    std::filesystem::remove_all(fixture.folder + "/listi-size-volume");
    std::filesystem::remove(fixture.folder + "/listi-size-unreadable");
    moveAncestor = fixture.parent;
    result = Listi::MeasureFolderSize(fixture.folder, fixture.identity, stop);
    Check(result.Partial() && result.bytes == 12 &&
              result.omissions.size() == 1 && result.omissions[0].path == fixture.parent &&
              result.omissions[0].reason == "Folder or its mount changed during the scan",
          "detect a removed ancestor binding after counting only the pinned folder");
    return 0;
  } catch (const std::exception &error) {
    std::cerr << "FAIL: " << error.what() << std::endl;
    return 1;
  }
}
