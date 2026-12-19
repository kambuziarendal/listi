// SPDX-License-Identifier: MIT
#include "Common.h"
#include "MainWindow.h"
#include "Pane.h"
#include "PanelTools.h"
#include "PathListPanel.h"
#include "SavedPlaces.h"
#include "SavedSearches.h"
#include "SearchResultsView.h"
#include <Application.h>
#include <Button.h>
#include <ColumnTypes.h>
#include <MenuBar.h>
#include <MenuItem.h>
#include <TextView.h>
#include <Window.h>
#include <cassert>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <unistd.h>

template<class Check>
static void Wait(BWindow *window, const char *note, Check check) {
  for (int i = 0; i < 400; ++i) {
    assert(window->Lock());
    bool done = check();
    window->Unlock();
    if (done) return;
    snooze(20000);
  }
  fprintf(stderr, "Timed out: %s\n", note);
  abort();
}

static BButton *FindButton(BView *view, const char *label) {
  if (auto *button = dynamic_cast<BButton *>(view))
    if (button->Label() && !strcmp(button->Label(), label)) return button;
  for (int32 i = 0; i < view->CountChildren(); ++i)
    if (auto *found = FindButton(view->ChildAt(i), label)) return found;
  return nullptr;
}

int main() {
  setvbuf(stdout, nullptr, _IOLBF, 0);
  BApplication app("application/x-vnd.Listi-path-import-test");
  char scratch[] = "/tmp/listi-import-menu-XXXXXX";
  assert(mkdtemp(scratch));
  namespace fs = std::filesystem;
  const auto root = fs::canonical(scratch);
  const char data[] = "./ordinary\0line\nbreak\0missing\0";
  std::ofstream(root / "ordinary") << "original";
  std::ofstream(root / "line\nbreak") << "newline";
  std::ofstream(root / "complete").write(data, sizeof(data) - 1);
  std::ofstream(root / "truncated").write(data, sizeof(data) - 2);

  const std::string literal = "  with spaces 'single' \"double\"; $(echo nope) *  ";
  std::ofstream(root / literal) << "literal";
  const std::string lines = "./ordinary\n" + literal + "\nmissing\n";
  std::ofstream(root / "lines") << lines;
  std::ofstream(root / "partial-lines") << lines << "ordinary";

  auto w = CreateMainWindow(Preferences{}, BMessenger{}, {}, false, {}, false);
  auto panel = static_cast<Listi::PanelTools *>(w->FindView("first panel tools"));
  auto &files = panel->Files();
  files.Navigate(root.c_str());
  w->Show();
  bool revealedNul = false;
  for (const char *list : {"partial-lines", "lines", "truncated", "complete", "complete"}) {
    const std::string name(list);
    const bool lf = name == "lines" || name == "partial-lines";
    const bool truncated = name == "truncated" || name == "partial-lines";
    const bool replace = name == "complete" && revealedNul;
    const std::string second = lf ? literal : "line\nbreak";
    Wait(w, "select list and invoke menu", [&] {
      if (files.IsScanning() || files.Path() != root.string() ||
          panel->Current() != Listi::PanelPage::Files) return false;
      files.MatchPattern(list, true);
      assert(files.Selected().size() == 1);
      auto menu = static_cast<BMenuBar *>(w->FindView("menu"));
      auto *item = menu->FindItem(lf ? Listi::kImportLineList : Listi::kImportPathList);
      assert(item && item->IsEnabled());
      return static_cast<BInvoker *>(item)->Invoke() == B_OK;
    });
    BWindow *picker = nullptr;
    Wait(w, "directory chooser", [&] {
      for (int i = 0; i < app.CountWindows(); ++i) {
        auto *v = app.WindowAt(i);
        if (v && v != w && v->Lock()) {
          if (!v->IsHidden() && !strcmp(v->Title(), lf ? "Choose working folder for LF path list"
                                                          : "Choose working folder for NUL path list"))
            picker = v;
          v->Unlock();
        }
      }
      return picker != nullptr;
    });
    Wait(picker, "confirm current working directory", [&] {
      auto *button = picker->DefaultButton();
      return button && button->IsEnabled() && static_cast<BInvoker *>(button)->Invoke() == B_OK;
    });
    Wait(w, "imported rows and status", [&] {
      auto *rows = dynamic_cast<Listi::SearchResultsView *>(w->FindView("search results"));
      if (!rows || rows->CountRows() != 2) return false;
      auto *status = static_cast<BTextView *>(w->FindView("import status"));
      auto *problems = static_cast<BTextView *>(w->FindView("import problems"));
      assert(strstr(status->Text(), truncated ? "Incomplete list:" : "List read:"));
      assert(strstr(status->Text(), "Producer status unknown"));
      assert(strstr(status->Text(), ("Working folder: " + root.string()).c_str()));
      assert(strstr(status->Text(), lf ? "Format: LF." : "Format: NUL."));
      if (lf && truncated) assert(strstr(status->Text(), "Last line has no LF"));
      if (lf || !truncated) assert(std::string(problems->Text()) == "Missing: " + (root / "missing").string() + "\n");
      assert(!strcmp(static_cast<BStringField *>(rows->RowAt(1)->GetField(0))->String(), lf ? literal.c_str() : "line\\nbreak"));
      rows->AddToSelection(rows->RowAt(1));
      rows->AddToSelection(rows->RowAt(0));
      auto selected = rows->SelectedHits();
      assert(selected.size() == 2 && selected[0].path == root / "ordinary" &&
             selected[1].path == root / second);
      printf("%s; selection in visible order\n", status->Text());
      if (truncated) {
        auto *close = dynamic_cast<BButton *>(panel->FindView("Close list"));
        assert(close && !strcmp(close->Label(), "×"));
        assert(close && static_cast<BInvoker *>(close)->Invoke() == B_OK);
      } else {
        rows->Deselect(rows->RowAt(replace ? 1 : 0));
        // Haiku's programmatic selection setter does not send the click notification.
        static_cast<BColumnListView *>(rows)->SelectionChanged();
        if (replace) {
          fs::rename(root / "ordinary", root / "saved");
          std::ofstream(root / "ordinary") << "replacement";
        }
      }
      return true;
    });
    if (!truncated) {
      Wait(w, "show original button", [&] {
        auto *show = FindButton(panel, "Show original");
        return show && show->IsEnabled() && static_cast<BInvoker *>(show)->Invoke() == B_OK;
      });
      if (!replace) {
        Wait(w, "literal original selected", [&] {
          return panel->Current() == Listi::PanelPage::Files && !files.IsScanning() &&
                 files.SelectedPath() == (root / second).string();
        });
        puts(lf ? "Show original selected the literal LF-listed name with quotes, spaces and metacharacters."
                : "Show original selected the actual newline name.");
        if (!lf) revealedNul = true;
      }
    }
  }
  Wait(w, "reveal refused replacement", [&] {
    auto *status = static_cast<BTextView *>(files.FindView("status"));
    return panel->Current() == Listi::PanelPage::Files && files.Selected().empty() &&
           strstr(status->Text(), "was replaced");
  });
  assert(std::ifstream(root / "ordinary").get() == 'r' && std::ifstream(root / "saved").get() == 'o');
  puts("Show original refused replacement; source bytes retained.");
  assert(w->Lock());
  w->Quit();
  fs::remove_all(root);
}
