// SPDX-License-Identifier: MIT
#include "Common.h"
#include "ImagePreview.h"
#include "MainWindow.h"
#include "Pane.h"
#include "PanelTools.h"
#include "SelectionQuickView.h"
#include <Application.h>
#include <Autolock.h>
#include <Button.h>
#include <MenuBar.h>
#include <MenuItem.h>
#include <StringView.h>
#include <Window.h>
#include <filesystem>
#include <fstream>
#include <iostream>

namespace fs = std::filesystem;
namespace {
void Check(bool ok, const char *reason) {
  if (!ok) throw std::runtime_error(reason);
}

template<class Predicate>
void Wait(BWindow &window, const char *reason, Predicate ready) {
  for (int attempt = 0; attempt < 400; ++attempt) {
    { BAutolock lock(&window); if (ready()) return; }
    snooze(25000);
  }
  throw std::runtime_error(reason);
}

void Key(BWindow &window, char key) {
  BAutolock lock(&window);
  char bytes[] = {key, 0};
  BMessage down(B_KEY_DOWN);
  down.AddString("bytes", bytes);
  down.AddInt32("raw_char", key);
  down.AddInt32("modifiers", 0);
  Check(window.PostMessage(&down, window.CurrentFocus()) == B_OK, "post key");
}

BMenuItem *Menu(BWindow &window) {
  window.MenusBeginning();
  return dynamic_cast<BMenuBar *>(window.FindView("menu"))->FindItem(Listi::kBrowseSelection);
}

void Open(BWindow &window) {
  BAutolock lock(&window);
  auto *item = Menu(window);
  Check(item && item->IsEnabled() && std::string(item->Label()) == "Browse selection in Quick view…",
        "menu must offer selection browsing");
  Check(static_cast<BInvoker *>(item)->Invoke() == B_OK, "invoke View menu");
}

void Visible(BWindow &window, const fs::path &file, size_t number, size_t total, bool missing = false) {
  Wait(window, "wrong inline file or selection position", [&] {
    auto *view = window.FindView("selection quick view");
    if (!view || view->IsHidden()) return false;
    auto *preview = dynamic_cast<ImagePreview *>(view->FindView("inspector"));
    auto *position = dynamic_cast<BStringView *>(view->FindView("selection position"));
    const auto text = std::to_string(number) + " of " + std::to_string(total) + ": " +
        file.filename().string() + (missing ? " (unavailable)" : "");
    return preview && position && position->Text() == text &&
        preview->File() == (missing ? "" : file.string()) &&
        static_cast<BButton *>(view->FindView("previous selected"))->IsEnabled() == (number > 1) &&
        static_cast<BButton *>(view->FindView("next selected"))->IsEnabled() == (number < total);
  });
}

void Close(BWindow &window) {
  Key(window, B_ESCAPE);
  Wait(window, "Escape must close selection browsing", [&] {
    return !window.FindView("selection quick view");
  });
}

void Run(const fs::path &root) {
  fs::create_directory(root/"left");
  fs::create_directory(root/"right");
  const auto folder = root/"right";
  for (int i = 1; i <= 6; ++i) {
    fs::copy_file(i % 2 ? "tests/photo-calendar/red.jpg" : "tests/photo-calendar/blue.jpg",
                  folder/("pick" + std::to_string(i) + ".jpg"));
  }
  // Unselected names sort between selected items. Extra rows give us real scroll.
  for (int i = 0; i < 100; ++i)
    std::ofstream(folder/("pick" + std::to_string(i) + "-skip.txt")) << i;

  Preferences prefs;
  prefs.workspace = Workspace::tviskipt;
  prefs.SetPaneMode(1, 0);
  prefs.SetPreview(true);
  auto *window = CreateMainWindow(prefs, {}, {}, false, {}, false);
  auto *right = dynamic_cast<Listi::PanelTools *>(window->FindView("second panel tools"));
  auto *left = dynamic_cast<Listi::PanelTools *>(window->FindView("first panel tools"));
  Check(right && left, "two file panels");
  auto &pane = right->Files();
  left->Files().Navigate((root/"left").c_str());
  pane.Navigate(folder.c_str());
  window->Show();
  Wait(*window, "complete file listings", [&]{
    return pane.LocationValid() && left->Files().LocationValid() && !pane.IsScanning() &&
        !left->Files().IsScanning() && pane.DisplayedRows().size() >= 106;
  });
  std::vector<std::string> selected;
  BView *focus;
  BPoint scroll;
  std::string focusedRow;
  ImagePreview *permanentInspector;
  {
    BAutolock lock(window);
    pane.FocusList();
    Check(!Menu(*window)->IsEnabled(), "empty selection must not open Quick view");
    pane.Sort({0, false});
    Check(pane.MatchPattern("*.jpg", true) == 6, "six selected pictures");
    pane.RestoreScroll({0, 150});
    focus = window->CurrentFocus();
    scroll = pane.ScrollPosition();
    focusedRow = pane.ExportModel().Focused()->path;
    selected = pane.Selected();
    Check(scroll.y > 0 && selected.size() == 6, "nonzero source scroll and selection");
    for (size_t i = 0; i < 6; ++i)
      Check(selected[i] == (folder / ("pick"+std::to_string(6-i)+".jpg")).string(),
            "descending display order");
    permanentInspector = dynamic_cast<ImagePreview *>(window->FindView("inspector"));
    Check(permanentInspector && !permanentInspector->IsHidden(), "permanent Inspector visible");
  }
  Open(*window);
  Visible(*window, selected[0], 1, 6);
  Key(*window, B_LEFT_ARROW);
  for (size_t i = 1; i < 6; ++i) {
    Key(*window, B_RIGHT_ARROW);
    Visible(*window, selected[i], i+1, 6);
  }
  Key(*window, B_RIGHT_ARROW);
  Key(*window, B_LEFT_ARROW);
  Visible(*window, selected[4], 5, 6);
  Close(*window);
  {
    BAutolock lock(window);
    Check(!left->IsHidden() && !permanentInspector->IsHidden(), "previous panel and Inspector restored");
    Check(window->CurrentFocus() == focus && pane.IsSource() && pane.ScrollPosition() == scroll &&
          pane.ExportModel().Focused()->path == focusedRow && pane.Selected() == selected,
          "selection, keyboard focus, focused row, pane and scroll restored");
  }
  Key(*window, B_SPACE);
  Wait(*window, "Space must still toggle the focused file, not open a preview", [&] {
    return pane.Selected().size() == 5 && !pane.ExportModel().IsSelected(focusedRow) &&
        !window->FindView("selection quick view");
  });
  {
    BAutolock lock(window);
    Check(pane.MatchPattern("pick3.jpg", true) == 1, "single-file selection");
  }
  Open(*window);
  Visible(*window, folder/"pick3.jpg", 1, 1);
  // Retain the original inode while placing a different file at the same path.
  fs::rename(folder/"pick3.jpg", root/"original.jpg");
  fs::copy_file("tests/photo-calendar/blue.jpg", folder/"pick3.jpg");
  Visible(*window, folder/"pick3.jpg", 1, 1, true);
  Close(*window);
  window->Lock();
  window->Quit();
  std::cout << "PASS View menu on right pane, six selected images in reverse display order, both boundaries, "
               "Escape restores focus/selection/scroll/permanent Inspector; Space toggles a file; empty, single and replaced file.\n";
}
}

int main() {
  BApplication app("application/x-vnd.Listi-SelectionQuickViewTest");
  char tmp[] = "/tmp/listi-selection-quick-view-XXXXXX";
  if (!mkdtemp(tmp)) return 1;
  try { Run(fs::canonical(tmp)); }
  catch (const std::exception &error) {
    std::cerr << "FAIL " << error.what() << std::endl;
    return 1;
  }
  fs::remove_all(tmp);
}
