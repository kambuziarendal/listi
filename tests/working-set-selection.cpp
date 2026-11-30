// SPDX-License-Identifier: MIT
#include "ApplicationServices.h"
#include "MainWindow.h"
#include "MessageStore.h"
#include "Pane.h"
#include "PanelTools.h"
#include "SavedPlaces.h"
#include "SavedSearches.h"
#include "StoredFields.h"
#include "TerminalPanel.h"
#include "WorkingSets.h"
#include <Application.h>
#include <Button.h>
#include <ColumnTypes.h>
#include <ColumnListView.h>
#include <ListView.h>
#include <MenuBar.h>
#include <MenuItem.h>
#include <TextControl.h>
#include <Window.h>
#include <cassert>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <mutex>

namespace fs = std::filesystem;
using namespace Listi;
static std::string privateStore;
extern "C" BString __real__Z12SettingsPathPKc(const char *);
extern "C" BString __wrap__Z12SettingsPathPKc(const char *name) {
  if (!strcmp(name, "Listi_working_sets")) return privateStore.c_str();
  return __real__Z12SettingsPathPKc(name);
}

template<class Condition>
static void Wait(const char *label, Condition ready) {
  for (int i = 0; i < 500; ++i) {
    if (ready()) return;
    snooze(20000);
  }
  fprintf(stderr, "Timeout: %s\n", label);
  abort();
}

static Pane &Files(BWindow *w, int side) {
  return static_cast<PanelTools *>(w->FindView(side ? "second panel tools" : "first panel tools"))->Files();
}

static void Ready(BWindow *w) {
  Wait("both directory scans completed", [&] {
    assert(w->Lock());
    const bool ready = !Files(w, 0).IsScanning() && !Files(w, 1).IsScanning() &&
                       Files(w, 0).LocationValid() && Files(w, 1).LocationValid();
    w->Unlock();
    return ready;
  });
}

static BWindow *Choose(BApplication &app, BWindow *owner, bool saving) {
  assert(owner->Lock());
  auto menu = static_cast<BMenuBar *>(owner->FindView("menu"));
  auto item = menu->FindItem(saving ? kSaveWorkingSet : kOpenWorkingSet);
  assert(item && !strcmp(item->Menu()->Name(), "Window"));
  assert(static_cast<BInvoker *>(item)->Invoke() == B_OK);
  owner->Unlock();
  BWindow *dialog = nullptr;
  Wait("working set chooser", [&] {
    for (int i = 0; i < app.CountWindows(); ++i) {
      auto *w = app.WindowAt(i);
      if (w && !strcmp(w->Title(), saving ? "Save working set" : "Open working set")) {
        dialog = w;
        return true;
      }
    }
    return false;
  });
  assert(dialog->Lock());
  return dialog;
}

static void Accept(BWindow *dialog) {
  BMessenger target(dialog);
  auto *button = static_cast<BButton *>(dialog->FindView("working set accept"));
  assert(button && button->IsEnabled() && button->Invoke() == B_OK);
  dialog->Unlock();
  Wait("chooser accepted", [&] { return !target.IsValid(); });
}

static TerminalPanel *CLI(BWindow *window, int side) {
  return dynamic_cast<TerminalPanel *>(window->FindView(TerminalName(side)));
}

static void OpenCLI(BWindow *window, int side, const fs::path &expected) {
  assert(window->Lock());
  auto menu = static_cast<BMenuBar *>(window->FindView("menu"));
  auto item = menu->FindItem(side ? kRightCLI : kLeftCLI);
  assert(item && static_cast<BInvoker *>(item)->Invoke() == B_OK);
  window->Unlock();
  Wait("CLI started in expected folder", [&] {
    assert(window->Lock());
    auto *panel = CLI(window, side);
    bool ready = panel && panel->Active() && panel->StartFolder() == expected.string();
    window->Unlock();
    return ready;
  });
}

static void Enter(TerminalPanel &panel, const char *command) {
  for (auto bytes : {command, "\n"}) {
    BMessage key(B_KEY_DOWN);
    key.AddString("bytes", bytes);
    assert(panel.HandleKey(&key));
  }
}

static std::string FirstLine(const fs::path &file) {
  std::string line;
  std::ifstream input(file);
  std::getline(input, line);
  return line;
}

int main() {
  BApplication app("application/x-vnd.Listi-working-set-selection-test");
  char scratch[] = "/tmp/listi-working-selection-XXXXXX";
  assert(mkdtemp(scratch));
  const auto root = fs::canonical(scratch), left = root / "left", right = root / "right";
  privateStore = (root / "sets").string();
  for (const auto &folder : {left, right}) {
    fs::create_directory(folder);
    for (const char *name : {"left-choice", "right-choice", "left-two", "left-gone", "left-replaced", "other"})
      std::ofstream(folder / name) << name;
  }
  Preferences prefs;
  prefs.workspace = Workspace::tviskipt;
  std::mutex lock;
  std::optional<BrowserRequest> opened;
  BrowserRequest seed;
  seed.localLayout = true;
  auto w = CreateMainWindow(prefs, {}, {}, false, {}, false, seed, [&](BrowserRequest request) {
    std::lock_guard<std::mutex> guard(lock);
    opened = std::move(request);
    return true;
  });
  const auto shellLeft = root / "CLI left", shellRight = root / "CLI right";
  fs::create_directory(shellLeft);
  fs::create_directory(shellRight);
  Files(w, 0).Navigate(shellLeft.c_str());
  Files(w, 1).Navigate(shellRight.c_str());
  w->Show();
  Ready(w);
  OpenCLI(w, 0, shellLeft);
  OpenCLI(w, 1, shellRight);
  assert(w->Lock());
  Enter(*CLI(w, 0), "printf x >> once");
  w->Unlock();
  Wait("original command completed", [&] { return FirstLine(shellLeft / "once") == "x"; });
  assert(w->Lock());
  Files(w, 0).Navigate(left.c_str());
  Files(w, 1).Navigate(right.c_str());
  w->Unlock();
  Ready(w);
  assert(w->Lock());
  assert(Files(w, 0).MatchPattern("left-*", true) == 4);
  assert(Files(w, 1).MatchPattern("right-*", true) == 1);
  w->Unlock();
  auto dialog = Choose(app, w, true);
  static_cast<BTextControl *>(dialog->FindView("set name"))->SetText("Selection test");
  Accept(dialog);
  auto store = LoadMessageStore(privateStore, true);
  auto set = StoredItem(store, "set", 0);
  auto snapshot = StoredItem(set, "window", 0);
  for (int i = 0; i < 2; ++i) {
    auto panel = StoredItem(snapshot, "panel", i);
    auto tab = StoredItem(panel, "tab", panel.GetInt32("active", -1));
    assert(StoredCount(tab, "selected") == (i ? 1 : 4));
    assert(fs::path(panel.GetString("cliStartFolder", "")) == (i ? shellRight : shellLeft));
    assert(panel.RemoveName("cliStartFolder") == B_OK);
    assert(tab.RemoveName("selected") == B_OK);
    assert(panel.ReplaceMessage("tab", panel.GetInt32("active", -1), &tab) == B_OK);
    assert(snapshot.ReplaceMessage("panel", i, &panel) == B_OK);
  }
  assert(set.ReplaceMessage("window", 0, &snapshot) == B_OK);
  assert(set.ReplaceString("name", "Legacy") == B_OK && store.AddMessage("set", &set) == B_OK);
  SaveMessageStore(privateStore, store);
  assert(w->Lock());
  assert(Files(w, 0).MatchPattern("other", true) == 1 && Files(w, 1).MatchPattern("other", true) == 1);
  w->Unlock();
  fs::remove(left / "left-gone");
  fs::rename(left / "left-replaced", left / "old");
  std::ofstream(left / "left-replaced") << "replacement";
  for (int attempt = 0; attempt < 3; ++attempt) {
    const bool legacy = attempt == 2;
    if (attempt == 1)
      fs::rename(shellRight, root / "renamed CLI");
    dialog = Choose(app, w, false);
    static_cast<BListView *>(dialog->FindView("working set choices"))->Select(legacy);
    Accept(dialog);
    BrowserRequest request;
    {
      std::lock_guard<std::mutex> guard(lock);
      assert(opened && opened->workingSet);
      request = std::move(*opened);
      opened.reset();
    }
    auto restored = CreateMainWindow(prefs, {}, {}, false, {}, false, std::move(request));
    restored->Show();
    Ready(restored);
    assert(restored->Lock());
    for (int i = 0; i < 2; ++i) {
      assert(fs::path(Files(restored, i).Path()) == (i ? right : left));
      std::set<std::string> expected;
      if (!legacy)
        expected = i ? std::set<std::string>{(right / "right-choice").string()} :
                       std::set<std::string>{(left / "left-choice").string(), (left / "left-two").string()};
      const auto selected = Files(restored, i).Selected();
      assert(std::set<std::string>(selected.begin(), selected.end()) == expected);
      auto *rows = dynamic_cast<BColumnListView *>(Files(restored, i).FindView("files"));
      assert(rows && !rows->IsHidden());
      std::set<std::string> highlighted;
      for (auto row = rows->CurrentSelection(); row; row = rows->CurrentSelection(row)) {
        auto *field = static_cast<BStringField *>(row->GetField(0));
        highlighted.insert(((i ? right : left) / field->String()).string());
      }
      assert(highlighted == expected);
    }
    assert(!BrowserHasCLIs(restored));
    restored->Unlock();
    for (int side = 0; side < 2; ++side) {
      const auto expected = side ? (attempt == 0 ? shellRight : right) : (legacy ? left : shellLeft);
      const auto receipt = "cwd-" + std::to_string(attempt);
      OpenCLI(restored, side, expected);
      assert(restored->Lock());
      Enter(*CLI(restored, side), ("pwd > " + receipt).c_str());
      restored->Unlock();
      Wait("new shell verified actual cwd", [&] {
        return FirstLine(expected / receipt) == expected.string();
      });
    }
    assert(restored->Lock());
    assert(CloseBrowserCLIs(restored));
    restored->Quit();
  }
  puts("Window menus: saved and reread 4 left + 1 right; restored 2 left + 1 right after removal and replacement. Legacy set restored both panels without marks.");
  assert(w->Lock());
  assert(Files(w, 0).SelectedPath() == (left / "other").string());
  assert(Files(w, 1).SelectedPath() == (right / "other").string());
  assert(CLI(w, 0)->Active() && CLI(w, 1)->Active());
  assert(CLI(w, 0)->StartFolder() == shellLeft.string() && CLI(w, 1)->StartFolder() == shellRight.string());
  assert(FirstLine(shellLeft / "once") == "x" && !fs::exists(left / "once"));
  assert(CloseBrowserCLIs(w));
  puts("Window menus: no shell launched on restore; Left/Right CLI pwd verified saved, missing and legacy folders; original sessions stayed open and command marker was not repeated.");
  w->Quit();
  fs::remove_all(root);
}
