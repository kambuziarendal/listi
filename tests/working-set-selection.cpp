// SPDX-License-Identifier: MIT
#include "support/CopyReportSettings.h"
#include "ApplicationServices.h"
#include "CommandPalette.h"
#include "MainWindow.h"
#include "MessageStore.h"
#include "Pane.h"
#include "PropertiesWindow.h"
#include <Node.h>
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
#include <MenuField.h>
#include <MenuItem.h>
#include <TextControl.h>
#include <TextView.h>
#include <StringView.h>
#include <Window.h>
#include <cassert>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <sys/wait.h>
#include <unistd.h>

namespace fs = std::filesystem;
using namespace Listi;
static std::string privateStore;
extern "C" BString __wrap__Z12SettingsPathPKc(const char *name) {
  if (!strcmp(name, "Listi_working_sets")) return privateStore.c_str();
  return AuditSettingsPath(name);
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

static BWindow *WaitWindow(BApplication &app, const char *title) {
  BWindow *found = nullptr;
  Wait(title, [&] {
    for (int i = 0; i < app.CountWindows(); ++i) {
      auto *candidate = app.WindowAt(i);
      if (candidate && !strcmp(candidate->Title(), title)) {
        found = candidate;
        return true;
      }
    }
    return false;
  });
  return found;
}

static BWindow *PaletteQuery(BApplication &app, BWindow *owner, const char *needle) {
  assert(owner->Lock());
  auto *bar = static_cast<BMenuBar *>(owner->FindView("menu"));
  auto *item = bar->FindItem(kCommandPalette);
  uint32 modifiers = 0;
  assert(item && !strcmp(item->Menu()->Name(), "View"));
  assert(toupper(item->Shortcut(&modifiers)) == 'K' && (modifiers & B_SHIFT_KEY));
  assert(static_cast<BInvoker *>(item)->Invoke() == B_OK);
  owner->Unlock();
  auto *palette = WaitWindow(app, "Command palette");
  assert(palette->Lock());
  auto *search = static_cast<BTextControl *>(palette->FindView("palette query"));
  assert(search->TextView()->IsFocus());
  for (const char *p = needle; *p; ++p) {
    BMessage key(B_KEY_DOWN);
    const char bytes[] = {*p, 0};
    key.AddString("bytes", bytes);
    key.AddInt8("byte", *p);
    assert(palette->PostMessage(&key, search->TextView()) == B_OK);
  }
  palette->Unlock();
  Wait("typed filter applied", [&] {
    assert(palette->Lock());
    auto *rows = static_cast<BListView *>(palette->FindView("palette results"));
    const auto *first = static_cast<BStringItem *>(rows->ItemAt(0));
    const bool ready = !strcmp(search->Text(), needle) &&
        (first ? BString(first->Text()).IFindFirst(needle) >= 0 :
         !strcmp(static_cast<BStringView *>(palette->FindView("palette status"))->Text(), "No matches"));
    palette->Unlock();
    return ready;
  });
  assert(palette->Lock());
  return palette;
}

static void PaletteKey(BWindow *palette, char code) {
  BMessage key(B_KEY_DOWN);
  const char bytes[] = {code, 0};
  key.AddString("bytes", bytes);
  palette->DispatchMessage(&key, palette->CurrentFocus());
}

static void FinishPalette(BWindow *palette, char code) {
  BMessenger target(palette);
  PaletteKey(palette, code);
  palette->Unlock();
  Wait("palette closed", [&] { return !target.IsValid(); });
}

static void TestPalette(BApplication &app, BWindow *owner, const fs::path &left,
                        const fs::path &right, const fs::path &destination) {
  assert(owner->Lock());
  Files(owner, 1).Activate();
  owner->Unlock();
  Wait("right panel active", [&] {
    assert(owner->Lock());
    bool ready = Files(owner, 1).IsSource();
    owner->Unlock();
    return ready;
  });
  auto *palette = PaletteQuery(app, owner, "sELeCt");
  auto results = [](BWindow *p) { return static_cast<BListView *>(p->FindView("palette results")); };
  auto *rows = results(palette);
  bool action = false, folder = false, set = false;
  for (int i = 0; i < rows->CountItems(); ++i) {
    std::string label = static_cast<BStringItem *>(rows->ItemAt(i))->Text();
    action |= label.find("Action:") == 0;
    folder |= label.find("Folder:") == 0;
    set |= label.find("Working set:") == 0;
  }
  assert(action && folder && set);
  PaletteKey(palette, B_DOWN_ARROW);
  assert(rows->CurrentSelection() == 1);
  PaletteKey(palette, B_UP_ARROW);
  assert(rows->CurrentSelection() == 0);
  FinishPalette(palette, B_ESCAPE);

  palette = PaletteQuery(app, owner, "no such entry 83147");
  assert(results(palette)->CountItems() == 0);
  PaletteKey(palette, B_ENTER);
  FinishPalette(palette, B_ESCAPE);

  const char *renameAction = "Action: Files / Rename";
  palette = PaletteQuery(app, owner, renameAction);
  rows = results(palette);
  auto *first = static_cast<BStringItem *>(rows->ItemAt(0));
  assert(first && !strcmp(first->Text(), renameAction) && rows->CurrentSelection() == 0);
  // Bulk rename matches the same words, but not the whole phrase.
  bool foundBulkRename = false;
  for (int32 i = 1; i < rows->CountItems(); ++i) {
    auto *row = static_cast<BStringItem *>(rows->ItemAt(i));
    if (!strcmp(row->Text(), "Action: Files / Files and folders / Bulk rename...")) foundBulkRename = true;
  }
  assert(foundBulkRename);
  FinishPalette(palette, B_ENTER);
  Wait("ordinary rename confirmation", [&] {
    assert(owner->Lock());
    auto *cancel = dynamic_cast<BButton *>(owner->FindView("Cancel"));
    bool prompt = cancel && owner->FindView("question");
    if (prompt) assert(cancel->Invoke() == B_OK);
    owner->Unlock();
    return prompt;
  });
  Wait("rename canceled", [&] {
    assert(owner->Lock());
    bool done = owner->FindView("question") == nullptr;
    owner->Unlock();
    return done;
  });
  assert(FirstLine(right / "other") == "other");
  palette = PaletteQuery(app, owner, "Folder: Selection destination");
  assert(results(palette)->CountItems() == 1);
  FinishPalette(palette, B_ENTER);
  Wait("right navigated, left stayed", [&] {
    assert(owner->Lock());
    bool done = fs::path(Files(owner, 1).Path()) == destination &&
                Files(owner, 1).LocationValid() && fs::path(Files(owner, 0).Path()) == left;
    owner->Unlock();
    return done;
  });
  palette = PaletteQuery(app, owner, "Working set: Legacy");
  FinishPalette(palette, B_ENTER);
  auto *chooser = WaitWindow(app, "Open working set");
  assert(chooser->Lock());
  auto *sets = static_cast<BListView *>(chooser->FindView("working set choices"));
  assert(sets->CurrentSelection() == 1);
  Accept(chooser);
}

static void TestTerminalHere(BWindow *window, const fs::path &root) {
  const auto folder = root / "Desktop" / "Musikk og lyd's";
  assert(fs::create_directories(folder));
  assert(window->Lock());
  assert(!BrowserHasCLIs(window));
  Files(window, 1).Navigate(folder.c_str());
  window->Unlock();
  Ready(window);

  assert(window->Lock());
  assert(Files(window, 1).Path() == folder.string());
  Files(window, 1).FocusList();
  window->MenusBeginning();
  auto *menu = static_cast<BMenuBar *>(window->FindView("menu"));
  auto *item = menu->FindItem(kTerminal);
  assert(item && item->IsEnabled() && static_cast<BInvoker *>(item)->Invoke() == B_OK);
  window->MenusEnded();
  window->Unlock();

  Wait("Terminal here opened the focused right panel", [&] {
    assert(window->Lock());
    auto *panel = CLI(window, 1);
    const bool ready = panel && panel->Active() && !panel->IsHidden() &&
                       panel->StartFolder() == folder.string();
    assert(!CLI(window, 0) || !CLI(window, 0)->Active());
    window->Unlock();
    return ready;
  });
  assert(window->Lock());
  const auto receipt = root / "here-cwd";
  Enter(*CLI(window, 1), ("pwd -P > " + receipt.string()).c_str());
  window->Unlock();
  Wait("Terminal here verified physical cwd", [&] {
    return FirstLine(receipt) == folder.string();
  });
  assert(window->Lock());
  assert(CloseBrowserCLIs(window));
  window->Unlock();
}

static void MediaButton(const fs::path &root, bool dual) {
  Preferences prefs;
  prefs.workspace = dual ? Workspace::tviskipt : Workspace::einn;
  const int side = dual ? 1 : 0;
  auto *window = CreateMainWindow(prefs, {}, {}, false, {}, false);
  auto *panel = static_cast<PanelTools *>(window->FindView(
      dual ? "second panel tools" : "first panel tools"));
  Files(window, side).Navigate(root.c_str());
  window->Show();
  Wait("media folder scan", [&] {
    assert(window->Lock());
    const auto &files = Files(window, side);
    const bool ready = !files.IsScanning() && files.LocationValid() && files.Path() == root.string();
    window->Unlock();
    return ready;
  });
  assert(window->Lock());
  auto *button = dynamic_cast<BButton *>(panel->FindView("enter media mode"));
  assert(button && !button->IsHidden() && button->IsEnabled() && button->Message());
  BMessage stale(*button->Message());
  assert(stale.ReplaceString("path", "/another-folder") == B_OK);
  window->MessageReceived(&stale);
  assert(panel->Current() == PanelPage::Files);
  BMessage replaced(*button->Message());
  assert(replaced.ReplaceInt64("node", -1) == B_OK);
  window->MessageReceived(&replaced);
  assert(panel->Current() == PanelPage::Files);
  assert(button->Invoke() == B_OK);
  window->Unlock();
  Wait("media button opened the original panel with its folder tree", [&] {
    assert(window->Lock());
    auto *page = panel->Page(PanelPage::Album);
    auto *tree = page ? page->FindView("media tree toggle") : nullptr;
    const bool ready = panel->Current() == PanelPage::Album && tree && !tree->IsHidden();
    window->Unlock();
    return ready;
  });
  assert(window->Lock());
  window->Quit();
}

// Each case starts in a fresh process: successful loads are cached.
static void UnavailableCLI(const fs::path &root, const char *expected) {
  privateStore = (root / "sets").string();
  Preferences prefs;
  prefs.workspace = Workspace::tviskipt;
  prefs.popupFeedback = false;
  auto *window = CreateMainWindow(prefs, {}, {}, false, {}, false);
  Files(window, 0).Navigate(root.c_str());
  Files(window, 1).Navigate(root.c_str());
  window->Show();
  Ready(window);
  assert(window->Lock());
  Files(window, 1).FocusList();
  window->MenusBeginning();
  auto *menu = static_cast<BMenuBar *>(window->FindView("menu"));
  auto *external = menu->FindItem(kTerminalWindow);
  assert(external && external->IsEnabled() && !strstr(external->Label(), "listi_tools"));
  for (uint32 action : {uint32(kTerminal), kLeftCLI, kRightCLI, kShowFloatingTerminal}) {
    auto *item = menu->FindItem(action);
    assert(item && item->IsEnabled() && strstr(item->Label(), "listi_tools"));
  }
  assert(static_cast<BInvoker *>(menu->FindItem(kTerminal))->Invoke() == B_OK);
  window->MenusEnded();
  window->Unlock();
  Wait("package explanation instead of a silent terminal command", [&] {
    assert(window->Lock());
    auto *notice = dynamic_cast<BTextView *>(window->FindView("operation attention text"));
    const bool visible = notice && !notice->IsHidden() && strstr(notice->Text(), expected) &&
                         strstr(notice->Text(), "listi_tools");
    assert(!BrowserHasCLIs(window));
    window->Unlock();
    return visible;
  });
  assert(window->Lock());
  window->Quit();
}

int main(int argc, char **argv) {
  const bool reopening = argc == 2;
  BApplication app(reopening ? "application/x-vnd.Listi-working-set-reopen-test"
                             : "application/x-vnd.Listi-working-set-selection-test");
  if (argc == 3 && !strcmp(argv[1], "--media-button")) {
    privateStore = (fs::path(argv[2]) / "sets").string();
    const auto folder = fs::canonical(argv[2]) / "Desktop" / "Musikk og lyd";
    assert(fs::create_directories(folder));
    MediaButton(folder, false);
    MediaButton(folder, true);
    return 0;
  }
  if (argc == 4 && !strcmp(argv[1], "--unavailable-cli")) {
    UnavailableCLI(argv[2], argv[3]);
    return 0;
  }
  char scratch[] = "/tmp/listi-working-selection-XXXXXX";
  if (!reopening) assert(mkdtemp(scratch));
  const auto root = fs::canonical(reopening ? argv[1] : scratch), left = root / "left", right = root / "right";
  privateStore = (root / "sets").string();
  if (!reopening) {
    for (const auto &folder : {left, right}) {
      fs::create_directory(folder);
      for (const char *name : {"left-choice", "right-choice", "left-two", "left-gone", "left-replaced", "other"})
        std::ofstream(folder / name) << name;
    }
  }
  Preferences prefs;
  prefs.workspace = Workspace::tviskipt;
  std::mutex lock;
  std::optional<BrowserRequest> opened;
  BrowserRequest seed;
  seed.localLayout = true;
  const auto destination = root / "palette destination";
  if (!reopening) fs::create_directory(destination);
  SavedPlaces places;
  places.Add("Selection destination", destination.string());
  auto w = CreateMainWindow(prefs, {}, places, false, {}, false, seed, [&](BrowserRequest request) {
    std::lock_guard<std::mutex> guard(lock);
    opened = std::move(request);
    return true;
  });
  const auto shellLeft = root / "CLI left", shellRight = root / "CLI right";
  if (reopening) {
    w->Show();
    for (int attempt = 0; attempt < 3; ++attempt) {
      const bool legacy = attempt == 2;
      if (attempt == 1)
        fs::rename(shellRight, root / "renamed CLI");
      auto dialog = Choose(app, w, false);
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
        const auto sort = Files(restored, i).Sorting();
        assert(sort.column == (legacy ? 0 : (i ? 1 : 3)) && sort.ascending == bool(i));
        if (!legacy && !i) {
          // The rank was slot 4 at save time; this fresh pane has it in slot 3.
          std::vector<std::string> ranked;
          for (int row = 0; row < rows->CountRows(); ++row) {
            auto item = rows->RowAt(row);
            auto name = static_cast<BStringField *>(item->GetField(0))->String();
            if (!strcmp(name, "left-choice") || !strcmp(name, "left-two")) {
              ranked.emplace_back(name);
              assert(!strcmp(static_cast<BStringField *>(item->GetField(3))->String(),
                             !strcmp(name, "left-choice") ? "2" : "10"));
            }
          }
          assert((ranked == std::vector<std::string>{"left-two", "left-choice"}));
        }
      }
      assert(!BrowserHasCLIs(restored));
      auto *jobs = dynamic_cast<BMenuField *>(restored->FindView("job-picker"));
      assert(jobs && jobs->Menu()->CountItems() == 1); // Only Recent activity, no job reports.
      restored->Unlock();
      for (int side = 0; side < 2; ++side) {
        const auto expected = side ? (attempt == 0 ? shellRight : right) : (legacy ? left : shellLeft);
        // Keep test receipts outside watched panes: a scan while checking the
        // original selection is not part of opening a working set.
        const auto receipt = root / ("cwd-" + std::to_string(attempt) + "-" + std::to_string(side));
        OpenCLI(restored, side, expected);
        assert(restored->Lock());
        Enter(*CLI(restored, side), ("pwd > " + receipt.string()).c_str());
        restored->Unlock();
        Wait("new shell verified actual cwd", [&] {
          return FirstLine(receipt) == expected.string();
        });
      }
      assert(restored->Lock());
      assert(CloseBrowserCLIs(restored));
      restored->Quit();
    }
    puts("Window menus: native per-pane sort restored (named rank descending, size ascending); legacy unnamed slot fell back to Name.");
    puts("Window menus: saved and reread 4 left + 1 right; restored 2 left + 1 right after removal and replacement. Legacy set restored both panels without marks.");
    assert(w->Lock());
    w->Quit();
    return 0;
  }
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
  const char *rank = "Listi:test_rank";
  for (const auto &[leaf, value] : {std::pair<const char *, int32>{"left-choice", 2}, {"left-two", 10}}) {
    BNode file((left / leaf).c_str());
    assert(file.WriteAttr(rank, B_INT32_TYPE, 0, &value, sizeof(value)) == sizeof(value));
  }
  for (const char *attribute : {"BEOS:TYPE", rank}) {
    BMessage show(kShowAttributeColumn);
    show.AddString("attribute", attribute);
    Files(w, 0).MessageReceived(&show);
    w->Unlock();
    Ready(w);
    assert(w->Lock());
  }
  auto details = [&](BWindow *win, int side) {
    return dynamic_cast<BColumnListView *>(Files(win, side).FindView("files"));
  };
  details(w, 0)->SetSortColumn(details(w, 0)->ColumnAt(4), false, false);
  details(w, 1)->SetSortColumn(details(w, 1)->ColumnAt(1), false, true);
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
    assert(tab.GetInt32("sort", -1) == (i ? 1 : 4) && tab.GetBool("ascending", false) == bool(i));
    if (!i) {
      assert(!strcmp(tab.GetString("sortAttribute", ""), rank));
      assert(tab.RemoveName("sortAttribute") == B_OK);
    } else {
      assert(tab.RemoveName("sort") == B_OK && tab.RemoveName("ascending") == B_OK);
    }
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
  pid_t child = fork();
  assert(child >= 0);
  if (!child) {
    execl(argv[0], argv[0], root.c_str(), nullptr);
    _exit(127);
  }
  int status = 0;
  assert(waitpid(child, &status, 0) == child && WIFEXITED(status) && WEXITSTATUS(status) == 0);
  puts("A new Haiku process reopened the on-disk working sets through the Window menu with no queued jobs.");
  assert(w->Lock());
  assert(Files(w, 0).SelectedPath() == (left / "other").string());
  assert(Files(w, 1).SelectedPath() == (right / "other").string());
  assert(CLI(w, 0)->Active() && CLI(w, 1)->Active());
  assert(CLI(w, 0)->StartFolder() == shellLeft.string() && CLI(w, 1)->StartFolder() == shellRight.string());
  assert(FirstLine(shellLeft / "once") == "x" && !fs::exists(left / "once"));
  assert(CloseBrowserCLIs(w));
  puts("Window menus: no shell launched on restore; Left/Right CLI pwd verified saved, missing and legacy folders; original sessions stayed open and command marker was not repeated.");
  w->Unlock();
  TestPalette(app, w, left, right, destination);
  TestTerminalHere(w, root);
  {
    std::lock_guard<std::mutex> guard(lock);
    assert(opened && opened->workingSet && !strcmp(opened->workingSet->GetString("workingSetName", ""), "Legacy"));
  }
  puts("View menu palette: all three result types, arrows, Esc, no-match Enter, ordinary rename cancellation, right-only folder navigation and named working-set confirmation verified.");
  assert(w->Lock());
  w->Quit();
  fs::remove_all(root);
}
