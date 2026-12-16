// SPDX-License-Identifier: MIT
#include "Common.h"
#include "ImagePreview.h"
#include "MainWindow.h"
#include "Pane.h"
#include "PanelTools.h"
#include "SelectionQuickView.h"
#include "support/PreviewPaint.h"
#include <Application.h>
#include <Autolock.h>
#include <Bitmap.h>
#include <Button.h>
#include <MenuBar.h>
#include <MenuItem.h>
#include <Region.h>
#include <Screen.h>
#include <Roster.h>
#include <StringView.h>
#include <Window.h>
#include <atomic>
#include <cstring>
#include <spawn.h>
#include <filesystem>
#include <fstream>
#include <iostream>

// A successful render alone cannot detect the intermittent pre-exec hang.
// Observe the real launch; never substitute a bitmap or renderer result.
static std::atomic<bool> forkedRenderer{false};
extern "C" int __real_posix_spawn(pid_t*, const char*, const posix_spawn_file_actions_t*,
    const posix_spawnattr_t*, char* const[], char* const[]);
extern "C" int __wrap_posix_spawn(pid_t* child, const char* path,
    const posix_spawn_file_actions_t* actions, const posix_spawnattr_t* attributes,
    char* const argv[], char* const env[]) {
  if (std::strcmp(path, "/boot/system/bin/mutool") == 0 && (actions || attributes))
    forkedRenderer = true;
  return __real_posix_spawn(child, path, actions, attributes, argv, env);
}

namespace fs = std::filesystem;
namespace {
void Check(bool ok, const char *reason) {
  if (!ok) throw std::runtime_error(reason);
}

template<class Predicate>
void Wait(BWindow &window, const std::string &reason, Predicate ready) {
  for (int attempt = 0; attempt < 400; ++attempt) {
    {
      BAutolock lock(&window);
      Check(lock.IsLocked(), "lock window while waiting");
      if (ready()) return;
    }
    snooze(25000);
  }
  throw std::runtime_error(reason);
}

void Key(BWindow &window, char key) {
  BAutolock lock(&window);
  Check(lock.IsLocked(), "lock test window");
  char bytes[] = {key, 0};
  BMessage down(B_KEY_DOWN);
  down.AddString("bytes", bytes);
  down.AddInt8("byte", key);
  down.AddInt32("key", 0);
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
  Check(lock.IsLocked(), "lock test window");
  auto *item = Menu(window);
  Check(item && item->IsEnabled() && std::string(item->Label()) == "Browse selection in Quick view…",
        "menu must offer selection browsing");
  Check(static_cast<BInvoker *>(item)->Invoke() == B_OK, "invoke View menu");
}

enum class Swatch { Red, Blue, Background };

bool PreviewPixels(ImagePreview &preview, Swatch expected) {
  const int32 left = int32(preview.Bounds().Width()/2) - 2;
  const int32 top = int32(preview.Bounds().Height()/2) - 2;
  BRect sample = preview.ConvertToScreen(BRect(left, top, left+4, top+4));
  // A floating window can cover even the active front window. Haiku's
  // app_server returns the visible drawing region in view coordinates.
  auto uncovered = [&] {
    BRegion clip;
    preview.GetClippingRegion(&clip);
    for (int32 y = top; y <= top+4; ++y)
      for (int32 x = left; x <= left+4; ++x)
        if (!clip.Contains(x, y)) return false;
    return true;
  };
  BBitmap bitmap(BRect(0, 0, 4, 4), B_RGB32);
  if (!uncovered() || BScreen(preview.Window()).ReadBitmap(&bitmap, false, &sample) != B_OK ||
      !uncovered())
    return false;
  const auto background = ui_color(B_PANEL_BACKGROUND_COLOR);
  const auto *bits = static_cast<const uint8 *>(bitmap.Bits());
  for (int y = 0; y <= bitmap.Bounds().IntegerHeight(); ++y) {
    for (int x = 0; x <= bitmap.Bounds().IntegerWidth(); ++x) {
      const auto *pixel = bits + y*bitmap.BytesPerRow() + 4*x;
      if (expected == Swatch::Red && !(pixel[2] > 190 && pixel[1] < 60 && pixel[0] < 60)) return false;
      if (expected == Swatch::Blue && !(pixel[0] > 185 && pixel[1] < 60 && pixel[2] < 60)) return false;
      if (expected == Swatch::Background &&
          (pixel[2] != background.red || pixel[1] != background.green || pixel[0] != background.blue))
        return false;
    }
  }
  return true;
}

void Visible(BWindow &window, const fs::path &file, size_t number, size_t total, Swatch swatch) {
  const bool missing = swatch == Swatch::Background;
  std::string detail = "Quick view did not open for " + file.string();
  Wait(window, detail, [&] {
    auto *view = window.FindView("selection quick view");
    if (!view || view->IsHidden()) return false;
    auto *preview = dynamic_cast<ImagePreview *>(view->FindView("inspector"));
    auto *position = dynamic_cast<BStringView *>(view->FindView("selection position"));
    const auto text = std::to_string(number) + " of " + std::to_string(total) + ": " +
        file.filename().string() + (missing ? " (unavailable)" : "");
    if (preview && position) {
      const BPoint center = preview->ConvertToScreen(BPoint(preview->Bounds().Width()/2, preview->Bounds().Height()/2));
      detail = "Expected " + text + "; saw " + position->Text() + " / " + preview->File() +
          ", center " + std::to_string(int(center.x)) + "," + std::to_string(int(center.y)) +
          (window.IsActive() ? " (active)" : " (inactive)");
    }
    if (!preview || preview->IsHidden() || !position) return false;
    // ReadBitmap samples the screen, not the window's backing store.
    auto foreground = [&] {
      if (preview->Window() == &window && window.IsActive() && window.IsFront()) return true;
      detail += "; screen sample requires the active foreground Quick view window";
      return false;
    };
    return position->Text() == text &&
        preview->File() == (missing ? "" : file.string()) &&
        static_cast<BButton *>(view->FindView("previous selected"))->IsEnabled() == (number > 1) &&
        static_cast<BButton *>(view->FindView("next selected"))->IsEnabled() == (number < total) &&
        foreground() && PreviewPixels(*preview, swatch) && foreground();
  });
  std::cout << "PASS inline preview: " << file.filename() << " ("
            << (missing ? "background" : swatch == Swatch::Red ? "red" : "blue")
            << " pixels)" << std::endl;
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
  fs::copy_file("tests/ebook/harbour.epub", folder/"harbour.epub");
  for (int i = 1; i <= 6; ++i) {
    fs::copy_file(i % 2 ? "tests/photo-calendar/blue.jpg" : "tests/photo-calendar/red.jpg",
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
  const auto activation = be_roster->ActivateApp(be_app->Team());
  if (activation != B_OK) std::cerr << "ActivateApp: " << strerror(activation) << std::endl;
  {
    BAutolock lock(window);
    Check(lock.IsLocked(), "lock test window");
    window->Activate(true);
  }
  Wait(*window, "foreground window for screen readback", [&]{ return window->IsActive(); });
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
    Check(lock.IsLocked(), "lock test window");
    pane.FocusList();
    Check(!Menu(*window)->IsEnabled(), "empty selection must not open Quick view");
    pane.Sort({0, false});
  }
  // Details sorts its native rows asynchronously. Let the window looper run
  // between observations; matching the model's sort flag is not sufficient.
  std::vector<std::string> expected;
  for (int n = 6; n >= 1; --n)
    expected.push_back((folder / ("pick" + std::to_string(n) + ".jpg")).string());
  Wait(*window, "six JPEG rows visibly sorted by descending name", [&] {
    std::vector<std::string> displayed;
    for (const auto *row : pane.DisplayedRows())
      if (fs::path(row->path).extension() == ".jpg") displayed.push_back(row->path);
    return displayed == expected;
  });
  {
    BAutolock lock(window);
    Check(lock.IsLocked(), "lock test window");
    Check(pane.MatchPattern("*.jpg", true) == 6, "six selected pictures");
    pane.RestoreScroll({0, 150});
    focus = window->CurrentFocus();
    scroll = pane.ScrollPosition();
    focusedRow = pane.ExportModel().Focused()->path;
    selected = pane.Selected();
    Check(scroll.y > 0 && selected.size() == 6, "nonzero source scroll and selection");
    Check(selected == expected, "selection follows the displayed rows");
    permanentInspector = dynamic_cast<ImagePreview *>(window->FindView("inspector"));
    Check(permanentInspector && !permanentInspector->IsHidden(), "permanent Inspector visible");
  }
  Open(*window);
  Visible(*window, selected[0], 1, 6, Swatch::Red);
  Key(*window, B_LEFT_ARROW);
  for (size_t i = 1; i < 6; ++i) {
    Key(*window, B_RIGHT_ARROW);
    Visible(*window, selected[i], i+1, 6, i % 2 ? Swatch::Blue : Swatch::Red);
  }
  Key(*window, B_RIGHT_ARROW);
  Key(*window, B_LEFT_ARROW);
  Visible(*window, selected[4], 5, 6, Swatch::Red);
  Close(*window);
  {
    BAutolock lock(window);
    Check(lock.IsLocked(), "lock test window");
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
    Check(lock.IsLocked(), "lock test window");
    Check(pane.MatchPattern("pick3.jpg", true) == 1, "single-file selection");
  }
  Open(*window);
  Visible(*window, folder/"pick3.jpg", 1, 1, Swatch::Blue);
  // Retain the original inode while placing a different file at the same path.
  fs::rename(folder/"pick3.jpg", root/"original.jpg");
  fs::copy_file("tests/photo-calendar/red.jpg", folder/"pick3.jpg");
  Visible(*window, folder/"pick3.jpg", 1, 1, Swatch::Background);
  Close(*window);
  {
    BAutolock lock(window);
    Check(lock.IsLocked(), "lock test window");
    Check(pane.MatchPattern("harbour.epub", true) == 1, "select one EPUB");
  }
  Open(*window);
  std::string detail;
  auto bookControls = [&](bool firstPage) {
    auto* quick = window->FindView("selection quick view");
    auto* book = quick ? dynamic_cast<ImagePreview*>(quick->FindView("inspector")) : nullptr;
    detail = "inline file=" + (book ? book->File() : "<closed>") + "; permanent=" + permanentInspector->File();
    if (!book || book->IsHidden() || book->File() != (folder/"harbour.epub").string()) return false;
    PdfPaint painted;
    painted.swatches = true;
    capture = &painted;
    book->Draw(book->Bounds());
    capture = nullptr;
    detail += "; caption=" + painted.caption + "; red=" + std::to_string(painted.redInk)
        + "; text ink=" + std::to_string(painted.blackInk);
    const std::string page = firstPage ? "EPUB · page 1 of " : "EPUB · page 2 of ";
    if (painted.caption.find(page) == std::string::npos || !painted.blackInk ||
        painted.redInk != firstPage || painted.blueInk) return false;
    BButton *back = nullptr, *next = nullptr;
    for (int i=0; i<book->CountChildren(); ++i) {
      auto* button = dynamic_cast<BButton*>(book->ChildAt(i));
      if (button && std::string(button->Label())=="Next") next = button;
      if (button && std::string(button->Label())=="Previous") back = button;
    }
    if (!back || !next || next->IsHidden() || !next->IsEnabled() ||
        back->IsEnabled() == firstPage) return false;
    std::cout << "PASS " << detail << std::endl;
    if (firstPage) Check(next->Invoke()==B_OK, "advance EPUB page inside Quick view");
    return true;
  };
  Wait(*window, detail, [&]{return bookControls(true);});
  Wait(*window, detail, [&]{return bookControls(false);});
  Check(!forkedRenderer, "MuPDF must launch without fork-triggering spawn actions");
  Close(*window);
  Check(window->Lock(), "lock window for quit");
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
