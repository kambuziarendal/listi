// SPDX-License-Identifier: MIT
#include "Common.h"
#include "MainWindow.h"
#include "PanelTools.h"
#include "Pane.h"
#include <Application.h>
#include <Autolock.h>
#include <Button.h>
#include <MenuBar.h>
#include <MenuItem.h>
#include <TextView.h>
#include <Window.h>
#include <cassert>
#include <cstdio>
#include <filesystem>
#include <fstream>

namespace {
template<class F> void Wait(BWindow &window, const char *step, F condition) {
  const auto deadline = system_time() + 6000000;
  do {
    {
      BAutolock lock(&window);
      if (condition()) return;
    }
    snooze(20000);
  } while (system_time() < deadline);
  fprintf(stderr, "FAIL shortcut hints: %s\n", step);
  std::abort();
}
BButton *Button(BView *view, uint32 command) {
  auto *button = dynamic_cast<BButton *>(view);
  if (button && button->Message() && button->Message()->what == command) return button;
  for (int32 i = 0; i < view->CountChildren(); ++i)
    if (auto *found = Button(view->ChildAt(i), command)) return found;
  return nullptr;
}
}

int main() {
  BApplication app("application/x-vnd.Listi-ShortcutHintsTest");
  char tmp[] = "/tmp/listi-shortcuts-XXXXXX";
  assert(mkdtemp(tmp));
  const auto folder = std::filesystem::canonical(tmp);
  std::ofstream(folder / "sample") << "sample";
  Preferences prefs;
  prefs.workspace = Workspace::tviskipt;
  prefs.fullActionButtons = true;
  prefs.actionButtons = {6, 9}; // All, New folder
  prefs.tviskiptButtons = 1;
  BrowserRequest start;
  start.path = folder.string();
  auto *window = CreateMainWindow(prefs, {}, {}, false, {}, false, start);
  window->SetFlags(window->Flags() | B_ASYNCHRONOUS_CONTROLS);
  auto &pane = static_cast<Listi::PanelTools *>(window->FindView("first panel tools"))->Files();
  auto *hint = dynamic_cast<BTextView *>(window->FindView("shortcut hint"));
  assert(hint);
  window->Show();
  Wait(*window, "fixture in active pane", [&] {
    return pane.Path() == folder.string() && pane.LocationValid() && !pane.IsScanning();
  });
  BView *focus;
  auto activate = [&](bool mouse, uint32 command = kAll) {
    BAutolock lock(window);
    pane.Select(0);
    pane.FocusList();
    focus = window->CurrentFocus();
    auto *button = Button(window->FindView("workspace action buttons"), command);
    assert(button && !button->IsHidden() && button->IsEnabled());
    if (mouse) {
      const auto point = button->Bounds().LeftTop() + BPoint(2, 2);
      button->MouseDown(point);
      button->MouseUp(point);
    } else {
      button->KeyDown(" ", 1);
    }
  };
  auto applied = [&] { return pane.Selected().size() == 1; };
  auto setting = [&](bool value) {
    BAutolock lock(window);
    BMessage change(kSharedPreferences);
    change.AddBool("shortcutHints", value);
    window->MessageReceived(&change);
  };
  activate(true);
  Wait(*window, "mouse selects without hints by default", [&] { return applied() && hint->IsHidden(); });
  setting(true);
  auto setBinding = [&](char key) {
    BAutolock lock(window);
    auto *menu = static_cast<BMenuBar *>(window->FindView("menu"));
    menu->FindItem(kAll)->SetShortcut(key, 0);
  };
  setBinding(0);
  activate(true);
  Wait(*window, "click with no bound shortcut runs silently", [&] { return applied() && hint->IsHidden(); });
  setBinding('J'); // The hint must use the installed shortcut, not the toolbar label.
  activate(false);
  Wait(*window, "keyboard selects without hint", [&] { return applied() && hint->IsHidden(); });
  {
    BAutolock lock(window);
    pane.Select(0);
    auto *menu = static_cast<BMenuBar *>(window->FindView("menu"));
    assert(static_cast<BInvoker *>(menu->FindItem(kAll))->Invoke() == B_OK);
  }
  Wait(*window, "programmatic menu selection without hint", [&] { return applied() && hint->IsHidden(); });
  activate(true);
  Wait(*window, "click selects and shows binding without stealing focus", [&] {
    return applied() && !hint->IsHidden() && std::string(hint->Text()) == "All: Command+J" &&
           window->CurrentFocus() == focus;
  });
  Wait(*window, "hint expires and focus stays put", [&] {
    return hint->IsHidden() && window->CurrentFocus() == focus;
  });
  {
    BAutolock lock(window);
    BMessage commander(kSharedPreferences);
    commander.AddBool("commanderKeys", true);
    window->MessageReceived(&commander);
  }
  activate(true, kMkdir);
  Wait(*window, "mouse New folder hints only its menu shortcut even with legacy settings", [&] {
    return window->FindView("question") && !hint->IsHidden() &&
           std::string(hint->Text()) == "New folder: Command+N";
  });
  setting(false);
  {
    BAutolock lock(window);
    assert(hint->IsHidden());
    BMessage cancel(kInlineCancel);
    window->MessageReceived(&cancel);
  }
  assert(window->Lock());
  window->Quit();
  std::filesystem::remove_all(folder);
  puts("PASS shortcut hint opt-in, mouse and keyboard dispatch, expiry, disable and focus");
}
