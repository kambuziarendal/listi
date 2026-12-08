// SPDX-License-Identifier: MIT
#include "MainWindow.h"
#include "Pane.h"
#include "PanelTools.h"
#include "SavedSearches.h"
#include <Application.h>
#include <File.h>
#include <MenuBar.h>
#include <MenuItem.h>
#include <MessageFilter.h>
#include <ColumnListView.h>
#include <ColumnTypes.h>
#include <TextView.h>
#include <Screen.h>
#include <WindowScreen.h>
#include <cassert>
#include <cstdlib>
#include <cstring>
#include <dirent.h>
#include <filesystem>
#include <fstream>

namespace fs = std::filesystem;
static std::string unavailable, slow;
static std::atomic_bool holding{true}, entered{false}, returned{false};
extern "C" DIR *__real_opendir(const char *);
extern "C" DIR *__wrap_opendir(const char *path) {
  if (slow == path) {
    entered = true;
    while (holding) snooze(1000);
    returned = true;
  }
  if (unavailable == path) {
    errno = EACCES;
    return nullptr;
  }
  return __real_opendir(path);
}

// A key reaching the focused handler was not claimed by a Listi window filter.
class KeyWitness : public BMessageFilter {
public:
  int count = 0;
  KeyWitness() : BMessageFilter(B_KEY_DOWN) {}
  filter_result Filter(BMessage *, BHandler **) override {
    ++count;
    return B_SKIP_MESSAGE;
  }
};

// WindowAt() does not keep a transient window alive. Inspect only the
// looper locked by its port; it may already have closed since enumeration.
static BWindow *LockPeekWindow(const BMessenger &target) {
  if (!target.LockTarget()) {
    assert(!target.IsValid());
    return nullptr;
  }
  BLooper *looper = nullptr;
  target.Target(&looper);
  auto *window = dynamic_cast<BWindow *>(looper);
  if (window && !strcmp(window->Title(), "Listi: Folder peek"))
    return window;
  looper->Unlock();
  return nullptr;
}

int main(int argc, char **argv) {
  BApplication app("application/x-vnd.Listi-folder-peek-test");
  char temp[] = "/boot/home/listi-peek-XXXXXX";
  assert(mkdtemp(temp));
  fs::path root(temp);
  for (int i = 0; i < 80; ++i)
    fs::create_directory(root / ("row-" + std::to_string(i)));
  fs::copy_file("tests/inspector-still.png", root / "row-64" / "cover.png");
  std::string twelveRows;
  for (char letter = 'a'; letter <= 'l'; ++letter) {
    const std::string name(1, letter);
    assert(std::ofstream(root / "row-63" / name) << "entry");
    twelveRows += name + "\n";
  }
  auto target = root / "row-65";
  fs::create_directory(target / "child");
  assert(std::ofstream(target / "child" / "not-immediate") << "nested");
  assert(std::ofstream(target / "visible") << "unchanged");
  unavailable = (root / "row-68").string();
  slow = (root / "row-67").string();
  Preferences prefs;
  const bool restarted = argc == 3 && !strcmp(argv[2], "restart");
  if (restarted) {
    BFile file(argv[1], B_READ_ONLY);
    BMessage saved;
    assert(saved.Unflatten(&file) == B_OK);
    prefs.Load(saved);
  }
  prefs.workspace = Workspace::tviskipt;
  BrowserRequest request;
  request.path = temp;
  auto *window = CreateMainWindow(prefs, {}, {}, false, {}, false, request);
  auto &pane = static_cast<Listi::PanelTools *>(window->FindView("first panel tools"))->Files();
  pane.Navigate(temp);
  window->Show();
  assert(window->Lock());
  auto wait = [&](const char *label, auto ready) {
    for (int i = 0; i < 500 && !ready(); ++i) {
      window->Unlock();
      snooze(10000);
      assert(window->Lock());
    }
    if (!ready()) { fprintf(stderr, "Timeout: %s\n", label); abort(); }
  };
  wait("folder rows", [&] { return !pane.IsScanning() && pane.LocationValid(); });
  auto *list = dynamic_cast<BColumnListView *>(pane.FindView("files"));
  assert(list && pane.MatchPattern("row-61", true) == 1);
  pane.FocusList();
  auto *focus = window->CurrentFocus();
  const auto selection = pane.Selected();
  assert(selection.size() == 1 && selection[0] == (root / "row-61").string());
  auto surface = list->ScrollView();
  BPoint oldPointer;
  uint32 buttons;
  surface->GetMouse(&oldPointer, &buttons, false);
  oldPointer = surface->ConvertToScreen(oldPointer);
  auto pointAt = [&](const char *name) {
    BRow *row = nullptr;
    for (int i = 0; i < list->CountRows(); ++i) {
      auto *candidate = list->RowAt(i);
      auto field = static_cast<BStringField *>(candidate->GetField(0));
      if (!strcmp(field->String(), name)) row = candidate;
    }
    assert(row);
    list->ScrollTo(row);
    BRect rect;
    assert(list->GetRowRect(row, &rect));
    auto point = surface->ConvertToScreen(BPoint(25, floorf((rect.top + rect.bottom) / 2)));
    set_mouse_position(int32(point.x), int32(point.y));
    wait("pointer over intended row", [&] {
      BPoint mouse;
      surface->GetMouse(&mouse, &buttons, false);
      return list->RowAt(mouse) == row && surface->Bounds().Contains(mouse);
    });
    return surface->Bounds().LeftTop();
  };
  auto key = [&](uint32 what, int repeat = 0) {
    BMessage event(what);
    event.AddInt32("key", B_F3_KEY);
    const char bytes[] = {B_FUNCTION_KEY, 0};
    event.AddString("bytes", bytes);
    event.AddInt32("be:key_repeat", repeat);
    assert(window->PostMessage(&event, focus) == B_OK);
  };
  auto popups = [&](const char *wanted, bool wantCover = false) {
    int count = 0;
    for (int i = 0; i < app.CountWindows(); ++i) {
      BMessenger target(nullptr, app.WindowAt(i));
      if (auto *popup = LockPeekWindow(target)) {
        auto contents = dynamic_cast<BTextView *>(popup->FindView("peek contents"));
        auto *art = popup->FindView("peek cover");
        bool visible = contents && wanted && !strcmp(contents->Text(), wanted) &&
                       art && !art->IsHidden(art) == wantCover;
        if (visible && twelveRows == wanted) {
          float height = 0;
          BPoint last = contents->PointAt(contents->TextLength() - 2, &height);
          last.y += height - 1;
          visible = contents->Bounds().Contains(contents->PointAt(int32(0))) &&
                    contents->Bounds().Contains(last);
          BPoint pointer;
          uint32 pressed;
          surface->GetMouse(&pointer, &pressed, false);
          pointer = surface->ConvertToScreen(pointer);
          const auto screen = BScreen(window).Frame();
          const float h = popup->Frame().Height();
          if (pointer.y - screen.top >= h + 64 || screen.bottom - pointer.y >= h + 64)
            visible &= popup->Frame().bottom <= pointer.y - 64 ||
                       popup->Frame().top >= pointer.y + 64;
        }
        if (!wanted || visible) ++count;
        popup->Unlock();
      }
    }
    return count;
  };
  auto downstream = [&](BWindow *owner, BView *view) {
    auto witness = new KeyWitness;
    view->AddFilter(witness);
    owner->Unlock();
    int expected = 0;
    for (int key = B_F1_KEY; key <= B_F12_KEY; ++key) {
      for (int mask = 0; mask < 16; ++mask) {
        BMessage event(B_KEY_DOWN);
        event.AddInt32("key", key);
        event.AddString("bytes", std::string(1, B_FUNCTION_KEY).c_str());
        event.AddInt32("modifiers", (mask & 1 ? B_SHIFT_KEY : 0) | (mask & 2 ? B_CONTROL_KEY : 0) |
                                     (mask & 4 ? B_OPTION_KEY : 0) | (mask & 8 ? B_COMMAND_KEY : 0));
        assert(owner->PostMessage(&event, view) == B_OK);
        ++expected;
      }
    }
    BMessage barrier(B_GET_SUPPORTED_SUITES), reply;
    assert(BMessenger(owner).SendMessage(&barrier, &reply) == B_OK);
    assert(owner->Lock());
    assert(witness->count == expected && !popups(nullptr));
    view->RemoveFilter(witness);
    delete witness;
  };
  pointAt("row-65");
  downstream(window, focus);
  if (restarted) {
    set_mouse_position(int32(oldPointer.x), int32(oldPointer.y));
    window->Quit();
    fs::remove_all(root);
    puts("PASS restarted process: saved disabled preference leaves all function keys at the focused handler");
    return 0;
  }
  window->MenusBeginning();
  auto *peekItem = dynamic_cast<BMenuBar *>(window->FindView("menu"))->FindItem(kPeekFolder);
  assert(peekItem && peekItem->IsEnabled() && static_cast<BInvoker *>(peekItem)->Invoke() == B_OK);
  wait("menu opens the selected folder, not the hovered folder", [&] { return popups("Empty folder.") == 1; });
  BMessenger closing;
  for (int i = 0; i < app.CountWindows(); ++i) {
    BMessenger target(nullptr, app.WindowAt(i));
    if (auto *popup = LockPeekWindow(target)) {
      closing = target;
      assert(popup->PostMessage(B_QUIT_REQUESTED) == B_OK);
      popup->Unlock();
      break;
    }
  }
  assert(closing.IsTargetLocal());
  wait("menu preview closed", [&] { return !closing.IsValid() && popups(nullptr) == 0; });
  // Force the closing-between-discovery-and-lock case for this specific popup.
  assert(LockPeekWindow(closing) == nullptr);
  BMessage enable(kSharedPreferences);
  enable.AddBool("commanderKeys", true);
  window->MessageReceived(&enable);
  pane.FocusList();
  auto exercise = [&](const char *name, const char *expected, bool cover = false) {
    const auto scroll = pointAt(name);
    assert(scroll.y > 0);
    key(B_KEY_DOWN);
    wait(expected, [&] { return popups(expected, cover) == 1; });
    key(B_KEY_DOWN, 1);
    key(B_KEY_DOWN, 2);
    window->Unlock();
    BMessage barrier(B_GET_SUPPORTED_SUITES), reply;
    assert(BMessenger(window).SendMessage(&barrier, &reply) == B_OK);
    assert(window->Lock());
    assert(popups(nullptr) == 1 && window->CurrentFocus() == focus);
    key(B_KEY_UP);
    wait("release closes peek", [&] { return popups(nullptr) == 0; });
    assert(window->CurrentFocus() == focus && pane.Selected() == selection &&
           surface->Bounds().LeftTop() == scroll && pane.Path() == root.string());
  };
  exercise("row-63", twelveRows.c_str());
  exercise("row-64", "cover.png\n", true);
  exercise("row-65", "child/\nvisible\n");
  exercise("row-66", "Empty folder.");
  exercise("row-68", "Folder unavailable or changed.");
  const auto before = pointAt("row-67");
  key(B_KEY_DOWN);
  wait("reader held", [&] { return entered.load() && popups("Reading folder…") == 1; });
  key(B_KEY_UP);
  wait("release while reader is blocked", [&] { return popups(nullptr) == 0; });
  holding = false;
  wait("released worker", [&] { return returned.load(); });
  assert(window->CurrentFocus() == focus && pane.Selected() == selection &&
         surface->Bounds().LeftTop() == before && popups(nullptr) == 0);
  puts("PASS release closes the preview while its directory read is still blocked");
  BMessage disable(kSharedPreferences);
  disable.AddBool("commanderKeys", false);
  window->MessageReceived(&disable);
  downstream(window, focus);
  if (argc >= 2) {
    prefs.ApplyShared(enable);
    prefs.ApplyShared(disable);
    BFile file(argv[1], B_WRITE_ONLY | B_CREATE_FILE | B_ERASE_FILE);
    assert(prefs.Save().Flatten(&file) == B_OK);
  }
  puts("PASS F1-F12 and modifier combinations reach focus when default/off; menu peek independent of F3");
  set_mouse_position(int32(oldPointer.x), int32(oldPointer.y));
  window->Quit();
  std::string payload;
  std::getline(std::ifstream(target / "visible"), payload);
  assert(payload == "unchanged" && fs::is_empty(root / "row-66") && fs::is_empty(unavailable));
  fs::remove_all(root);
  puts("PASS F3 peeks at hovered (not selected) folder, immediate children only; repeat and release retain selection, scroll, path and focus; empty and unavailable folders are read-only");
}
