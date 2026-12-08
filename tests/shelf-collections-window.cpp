// SPDX-License-Identifier: MIT
#include "InlineAction.h"
#include "Common.h"
#include "ShelfCollections.h"
#include "ShelfWindow.h"
#include <Alert.h>
#include <Application.h>
#include <Button.h>
#include <ColumnListView.h>
#include <ColumnTypes.h>
#include <Entry.h>
#include <MenuBar.h>
#include <MenuItem.h>
#include <StringView.h>
#include <TextControl.h>
#include <Window.h>
#include <atomic>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>

using namespace Listi;
namespace fs = std::filesystem;
// Add a real reference after resolution but before the revision is committed.
static std::atomic<Shelf *> changeDuringLookup{nullptr};
extern "C" void __real__ZN5Listi22ResolveShelfReferencesERSt6vectorINS_10ShelfEntryESaIS1_EE(std::vector<ShelfEntry> &);
extern "C" void __wrap__ZN5Listi22ResolveShelfReferencesERSt6vectorINS_10ShelfEntryESaIS1_EE(std::vector<ShelfEntry> &entries) {
  __real__ZN5Listi22ResolveShelfReferencesERSt6vectorINS_10ShelfEntryESaIS1_EE(entries);
  if (auto *changing = changeDuringLookup.exchange(nullptr))
    changing->Add({entries.front().path + ".extra"});
}

namespace {
struct Fixture {
  fs::path root;
  Fixture() {
    char path[] = "/boot/home/Listi-collections-window-XXXXXX";
    const char *created = mkdtemp(path);
    if (!created)
      throw std::runtime_error("Cannot create UI test fixture.");
    root = fs::canonical(created);
  }
  ~Fixture() {
    std::error_code error;
    fs::remove_all(root, error);
  }
};

void Check(bool success, const char *name) {
  if (!success)
    throw std::runtime_error(name);
  std::cout << "PASS " << name << std::endl;
}

template <typename Condition> bool Until(Condition check) {
  for (int i = 0; i < 125; ++i) {
    if (check())
      return true;
    snooze(20000);
  }
  return false;
}

template <typename CheckView>
bool InWindow(BWindow *window, CheckView check) {
  if (!window || window->LockWithTimeout(20000) != B_OK)
    return false;
  const bool result = check(*window);
  window->Unlock();
  return result;
}

template <class View, typename Accept>
View *Find(BView *view, Accept accept) {
  if (auto *match = dynamic_cast<View *>(view); match && accept(*match))
    return match;
  for (int32 i = 0; i < view->CountChildren(); ++i)
    if (auto *found = Find<View>(view->ChildAt(i), accept))
      return found;
  return nullptr;
}

BButton *Button(BView &root, const char *label) {
  return Find<BButton>(&root, [&](BButton &button) {
    return button.Label() && std::strcmp(button.Label(), label) == 0;
  });
}

bool Click(BWindow *window, const char *label) {
  return InWindow(window, [&](BWindow &locked) {
    for (int32 i = 0; i < locked.CountChildren(); ++i)
      if (auto *button = Button(*locked.ChildAt(i), label))
        return button->IsEnabled() && button->Invoke() == B_OK;
    return false;
  });
}

BMenu *ShelfMenu(BWindow &window, const char *name) {
  auto *bar = dynamic_cast<BMenuBar *>(window.FindView("shelf menu"));
  auto *item = bar ? bar->FindItem(name) : nullptr;
  return item ? item->Submenu() : nullptr;
}

bool Menu(BWindow *window, const char *label, const char *named = nullptr,
          const char *menuName = "Collections") {
  return InWindow(window, [&](BWindow &locked) {
    auto *menu = ShelfMenu(locked, menuName);
    auto *item = menu ? menu->FindItem(label) : nullptr;
    if (named) {
      menu = item ? item->Submenu() : nullptr;
      item = menu ? menu->FindItem(named) : nullptr;
    }
    return item && item->IsEnabled() && static_cast<BInvoker *>(item)->Invoke() == B_OK;
  });
}

bool NarrowShelf(BWindow *window) {
  return InWindow(window, [](BWindow &locked) {
    if (locked.Bounds().Width() > 330)
      return false;
    for (const auto *label : {"Save collection…", "Refresh", "Relink...", "Remove from Shelf"}) {
      BButton *button = nullptr;
      for (int32 i = 0; i < locked.CountChildren() && !button; ++i)
        button = Button(*locked.ChildAt(i), label);
      if (!button || button->IsHidden() || !button->Bounds().IsValid() ||
          !locked.Frame().Contains(button->ConvertToScreen(button->Bounds())))
        return false;
    }
    auto *actions = ShelfMenu(locked, "Actions");
    if (!actions)
      return false;
    for (const auto *label : {"Copy all...", "Move all...", "Create archive...",
                              "Clear Shelf"}) {
      auto *item = actions->FindItem(label);
      if (!item || !item->IsEnabled())
        return false;
    }
    return true;
  });
}

bool NamePrompt(BWindow *window, const char *name, const char *buttonLabel) {
  return InWindow(window, [&](BWindow &locked) {
    auto *prompt =
        dynamic_cast<InlineAction *>(locked.FindView("shelf collection prompt"));
    if (!prompt || !prompt->Pending())
      return false;
    auto *field = Find<BTextControl>(prompt, [](const auto &) { return true; });
    auto *button = Button(*prompt, buttonLabel);
    if (!field || !button)
      return false;
    field->SetText(name);
    return button->Invoke() == B_OK;
  });
}

bool PromptClosed(BWindow *window) {
  return InWindow(window, [](BWindow &locked) {
    auto *prompt =
        dynamic_cast<InlineAction *>(locked.FindView("shelf collection prompt"));
    return prompt && !prompt->Pending();
  });
}

bool Alert(BApplication &app, int32 choice) {
  for (int32 i = 0; i < app.CountWindows(); ++i) {
    auto *alert = dynamic_cast<BAlert *>(app.WindowAt(i));
    if (InWindow(alert, [&](BWindow &) {
          return !alert->IsHidden() && alert->ButtonAt(choice) &&
                 alert->ButtonAt(choice)->Invoke() == B_OK;
        }))
      return true;
  }
  return false;
}

bool PickerVisible(BApplication &app) {
  for (int32 i = 0; i < app.CountWindows(); ++i)
    if (InWindow(app.WindowAt(i), [](BWindow &window) {
          const char *title = window.Title();
          return !window.IsHidden() && title &&
                 std::strncmp(title, "Listi: Relink ", 14) == 0;
        }))
      return true;
  return false;
}

bool NoAlerts(BApplication &app) {
  for (int32 i = 0; i < app.CountWindows(); ++i)
    if (dynamic_cast<BAlert *>(app.WindowAt(i)))
      return false;
  return true;
}

bool Status(BWindow *window, const char *prefix) {
  return InWindow(window, [&](BWindow &locked) {
    auto *view = dynamic_cast<BStringView *>(locked.FindView("shelf status"));
    return view && std::strncmp(view->Text(), prefix, std::strlen(prefix)) == 0;
  });
}

bool SelectMissing(BWindow *window) {
  return InWindow(window, [](BWindow &locked) {
    auto *list =
        dynamic_cast<BColumnListView *>(locked.FindView("shelf entries"));
    auto *row = list ? list->RowAt(0) : nullptr;
    auto *field = row ? dynamic_cast<BStringField *>(row->GetField(2)) : nullptr;
    if (!field || std::strcmp(field->String(), "Unavailable") != 0)
      return false;
    list->AddToSelection(row);
    list->SelectionChanged();
    return true;
  });
}

void CheckSwapSelection(BApplication &app, const fs::path &root) {
  const auto a = root / "alpha", b = root / "bravo", temporary = root / "temp";
  std::ofstream(a) << "first";
  std::ofstream(b) << "second";
  auto shelf = std::make_shared<Shelf>();
  shelf->Add({a.string(), b.string()});
  ShelfCollections saved;
  saved.Put("pair", shelf->Snapshot(), false);
  const auto store = (root / "pair-store").string();
  saved.Save(store);
  const auto pair = ShelfCollections::Load(store);
  shelf->Load(pair.Find("pair")->entries, shelf->Snapshot().revision);
  BMessenger target;
  OpenShelfWindow({}, shelf, target, BRect(50, 50, 590, 450), store);
  auto *window = app.WindowAt(0);
  Check(Until([&] { return Status(window, "Shelf refreshed."); }),
        "open Shelf with both saved references");
  Check(InWindow(window, [](BWindow &locked) {
    auto rows = dynamic_cast<BColumnListView *>(locked.FindView("shelf entries"));
    for (int32 i = 0; rows && i < rows->CountRows(); ++i) {
      auto row = rows->RowAt(i);
      auto name = static_cast<BStringField *>(row->GetField(0));
      if (std::string(name->String()) == "alpha") {
        rows->AddToSelection(row);
        rows->SelectionChanged();
        return true;
      }
    }
    return false;
  }), "highlight the first original before exchange");
  auto alphaAt = [&](int32 index) {
    return InWindow(window, [&](BWindow &locked) {
      auto rows = dynamic_cast<BColumnListView *>(locked.FindView("shelf entries"));
      auto row = rows ? rows->RowAt(index) : nullptr;
      return row && row == rows->CurrentSelection() &&
             std::string(static_cast<BStringField *>(row->GetField(0))->String()) == "alpha";
    });
  };
  Check(Until([&] { return Menu(window, "Move reference down", nullptr, "Actions"); }) &&
            Until([&] { return alphaAt(1); }) && shelf->Snapshot().entries[1].path == a.string(),
        "move selected reference down in both the visible and working order");
  Check(!Menu(window, "Move reference down", nullptr, "Actions") &&
            Menu(window, "Move reference up", nullptr, "Actions") &&
            Until([&] { return alphaAt(0); }) && shelf->Snapshot().entries[0].path == a.string(),
        "last reference cannot move down and can move back up");
  BMessage staleRemove;
  Check(Until([&] {
    return InWindow(window, [&](BWindow &locked) {
      BButton *button = nullptr;
      for (int32 i = 0; i < locked.CountChildren() && !button; ++i)
        button = Button(*locked.ChildAt(i), "Remove from Shelf");
      if (!button || !button->IsEnabled())
        return false;
      staleRemove = *button->Message();
      return true;
    });
  }), "capture Remove for the displayed revision");

  fs::rename(a, temporary);
  fs::rename(b, a);
  fs::rename(temporary, b);
  shelf->RefreshSavedReferences();
  target.SendMessage(&staleRemove);
  Check(Until([&] { return Status(window, "The Shelf changed."); }) &&
            shelf->Snapshot().entries.size() == 2,
        "reject a Remove from the stale displayed revision");
  Check(InWindow(window, [](BWindow &locked) {
    auto rows = dynamic_cast<BColumnListView *>(locked.FindView("shelf entries"));
    auto row = rows ? rows->CurrentSelection() : nullptr;
    return row && !rows->CurrentSelection(row) &&
           std::string(static_cast<BStringField *>(row->GetField(0))->String()) == "bravo";
  }), "highlight follows the original after the two names are exchanged");
  Check(Click(window, "Remove from Shelf") && Until([&] {
    auto now = shelf->Snapshot();
    return now.entries.size() == 1 && now.entries[0].path == a.string();
  }), "fresh Remove affects only the highlighted original");
  target.SendMessage(B_QUIT_REQUESTED);
  Check(Until([&] { return !target.IsValid(); }), "close exchanged Shelf");
}

void CheckSharedCollections(BApplication &app, const fs::path &root) {
  const auto store = (root / "shared-collections").string();
  const auto earlier = root / "earlier", replacement = root / "replacement",
             unrelated = root / "unrelated";
  Check(bool(std::ofstream(earlier) << "old Dinner") &&
            bool(std::ofstream(replacement) << "new Dinner") &&
            bool(std::ofstream(unrelated) << "Lunch"),
        "create all three shared collection originals");
  auto dinner = std::make_shared<Shelf>();
  auto lunch = std::make_shared<Shelf>();
  Check(dinner->Add({earlier.string()}) == 1 &&
            lunch->Add({unrelated.string()}) == 1,
        "prepare an original in each working Shelf");
  ShelfCollections initial;
  initial.Put("Dinner", dinner->Snapshot(), false);
  initial.Save(store);
  dinner->Clear();
  Check(dinner->Add({replacement.string()}) == 1,
        "prepare new references for the Dinner replacement");
  BMessenger first, second;
  OpenShelfWindow({}, dinner, first, BRect(50, 50, 590, 450), store);
  OpenShelfWindow({}, lunch, second, BRect(50, 50, 590, 450), store);
  auto *firstWindow = dynamic_cast<BWindow *>(first.Target(nullptr));
  auto *secondWindow = dynamic_cast<BWindow *>(second.Target(nullptr));
  Check(firstWindow && secondWindow && firstWindow != secondWindow,
        "open independent Shelf windows for the same collection store");
  Check(Until([&] { return Menu(firstWindow, "Save current Shelf..."); }),
        "invoke Save current Shelf in the first window");
  Check(Until([&] { return NamePrompt(firstWindow, "Dinner", "Save"); }),
        "submit Dinner in the first window");
  Check(Until([&] { return !NoAlerts(app); }),
        "leave Dinner's replacement confirmation open");
  Check(Until([&] { return Menu(secondWindow, "Save current Shelf..."); }),
        "invoke Save current Shelf in the second window");
  Check(Until([&] { return NamePrompt(secondWindow, "Lunch", "Save"); }),
        "submit Lunch in the second window");
  Check(Until([&] { return Status(secondWindow, "Saved collection"); }),
        "save Lunch from the second Shelf while Dinner awaits confirmation");
  Check(Until([&] { return Alert(app, 1); }) && Until([&] {
          const auto collections = ShelfCollections::Load(store);
          const auto *updated = collections.Find("Dinner");
          return updated && updated->entries[0].path == replacement.string();
        }), "confirm and replace only Dinner's references");
  const auto collections = ShelfCollections::Load(store);
  Check(collections.Find("Lunch") &&
            collections.Find("Lunch")->entries[0].path == unrelated.string(),
        "confirming Dinner keeps the collection saved by the other Shelf");
  Check(Until([&] { return Menu(firstWindow, "Save current Shelf..."); }) &&
            Until([&] { return NamePrompt(firstWindow, "Brunch", "Save"); }) &&
            Until([&] { return Status(firstWindow, "Saved collection “Brunch”"); }),
        "save Brunch after the second window has rendered its Collections menu");
  Check(Until([&] {
          return InWindow(secondWindow, [](BWindow &window) {
            window.MenusBeginning();
            auto *collections = ShelfMenu(window, "Collections");
            auto *load = collections ? collections->FindItem("Load") : nullptr;
            return load && load->Submenu()->FindItem("Brunch");
          });
        }), "opening Collections shows saves made by another Shelf window");
  first.SendMessage(B_QUIT_REQUESTED);
  second.SendMessage(B_QUIT_REQUESTED);
  Check(Until([&] { return !first.IsValid() && !second.IsValid(); }),
        "close both Shelf windows");
}

bool SubmitPicker(const BMessenger &window, int64 serial,
                  const fs::path &candidate) {
  entry_ref ref;
  if (BEntry(candidate.c_str(), false).GetRef(&ref) != B_OK)
    return false;
  // Deliver the same callback a confirmed Tracker file panel sends. The UI
  // invokes the real picker first; this avoids depending on Tracker icon order.
  BMessage chosen('sfrc');
  chosen.AddInt64("shelf picker", serial);
  chosen.AddRef("refs", &ref);
  return window.SendMessage(&chosen) == B_OK;
}
}

int main() {
  try {
    BApplication app("application/x-vnd.Listi-ShelfCollectionsWindowTest");
    Fixture fixture;
    const auto original = fixture.root / "original";
    const auto selected = fixture.root / "chosen";
    const auto movedFolder = fixture.root / "moved";
    const auto store = (fixture.root / "isolated-settings").string();
    std::ofstream(original) << "original";
    std::ofstream(selected) << "selected";
    auto shelf = std::make_shared<Shelf>();
    shelf->Add({original.string()});
    BMessenger messenger;
    OpenShelfWindow({}, shelf, messenger, BRect(50, 50, 590, 450), store);
    auto *window = app.WindowAt(0);
    Check(window && messenger.IsValid(), "open actual Shelf window");

    Check(Until([&] { return NarrowShelf(window); }) &&
              InWindow(window, [](BWindow &locked) {
                return std::abs(locked.Bounds().Height() - 320) <= 2;
              }), "Shelf initially uses about half the area of the opening lister");
    Check(InWindow(window, [](BWindow &locked) {
            locked.ResizeTo(280, locked.Bounds().Height());
            return true;
          }) && Until([&] { return NarrowShelf(window); }),
          "narrow Shelf fits direct controls and keeps every action available");
    const BMessenger resizedShelf = messenger;
    auto userSize = [](BRect frame) { return frame.Width() == 420 && frame.Height() == 340; };
    auto resize = [](BWindow &locked) {
      locked.ResizeTo(420, 340);
      return true;
    };
    auto resized = [&](BWindow &locked) { return userSize(locked.Bounds()); };
    Check(Until([&] { return InWindow(window, resize); }) &&
              Until([&] { return InWindow(window, resized); }),
          "resize the open Shelf");
    OpenShelfWindow({}, shelf, messenger, BRect(0, 0, 900, 700), store);
    // Read the frame on the Shelf looper after it has handled the show request.
    BMessage getFrame(B_GET_PROPERTY), reply;
    getFrame.AddSpecifier("Frame");
    BRect frame;
    Check(messenger == resizedShelf &&
              messenger.SendMessage(&getFrame, &reply, 2000000, 2000000) == B_OK &&
              reply.FindRect("result", &frame) == B_OK && userSize(frame),
          "showing an existing Shelf preserves its user-selected size");

    BMessage feedback(kSharedPreferences);
    feedback.AddBool("popupFeedback", true);
    Check(messenger.SendMessage(&feedback) == B_OK && Menu(window, "Save current Shelf..."),
          "enable popup questions in an existing Shelf");
    Check(Until([&] {
      for (int32 i = 0; i < app.CountWindows(); ++i) {
        auto *candidate = app.WindowAt(i);
        if (candidate != window && InWindow(candidate, [](BWindow &dialog) {
              return dialog.Feel() == B_MODAL_SUBSET_WINDOW_FEEL &&
                     dialog.FindView("question") != nullptr;
            }) && Click(candidate, "Cancel"))
          return true;
      }
      return false;
    }) && Until([&] { return PromptClosed(window); }) && !fs::exists(store),
          "cancel a real Shelf popup without creating the collection");
    BMessage missingCollection('sflc');
    missingCollection.AddString("collection", "not saved");
    Check(messenger.SendMessage(&missingCollection) == B_OK &&
              Until([&] { return Alert(app, 0); }) && Until([&] { return NoAlerts(app); }),
          "a new failed Shelf action opens a dismissible error");
    feedback.ReplaceBool("popupFeedback", false);
    Check(messenger.SendMessage(&feedback) == B_OK &&
              messenger.SendMessage(&missingCollection) == B_OK &&
              Until([&] { return Status(window, "That saved collection no longer exists."); }) &&
              NoAlerts(app), "switching back restores inline Shelf errors");

    Check(Until([&] { return Menu(window, "Save current Shelf..."); }),
          "invoke Save current Shelf after native window resize");
    Check(Until([&] { return NamePrompt(window, "Cancelled", "Cancel"); }),
          "invoke Cancel in the visible naming prompt");
    Check(Until([&] { return PromptClosed(window); }) && !fs::exists(store),
          "cancel name prompt without creating settings");
    Check(Click(window, "Save collection…") &&
              Until([&] { return NamePrompt(window, "Dinner", "Save"); }) &&
              Until([&] { return Status(window, "Saved collection"); }),
          "save the populated Shelf using its direct button");
    const auto saved = ShelfCollections::Load(store);
    const auto *dinner = saved.Find("Dinner");
    Check(dinner && dinner->entries.size() == 1 &&
              dinner->entries.front().path == original.string(),
          "direct button saves the named collection without selecting a row");

    shelf->Clear();
    shelf->Add({selected.string()});
    Check(Menu(window, "Save current Shelf...") &&
              Until([&] { return NamePrompt(window, "Dinner", "Save"); }) &&
              Until([&] { return Alert(app, 0); }) &&
              Until([&] { return NoAlerts(app) && PromptClosed(window); }),
          "duplicate name opens a cancellable replacement alert");
    const auto stored = ShelfCollections::Load(store);
    Check(stored.Find("Dinner")->entries[0].path == original.string(),
          "cancel does not silently overwrite a saved collection");

    Check(Menu(window, "Load", "Dinner") &&
              Until([&] { return Alert(app, 0); }) &&
              Until([&] { return NoAlerts(app); }) &&
              shelf->Snapshot().entries[0].path == selected.string(),
          "declining load leaves the working Shelf alone");
    Check(Menu(window, "Clear Shelf", nullptr, "Actions") &&
              Until([&] { return shelf->Snapshot().entries.empty(); }),
          "clear current Shelf through its Actions menu");
    Check(Until([&] {
            return InWindow(window, [](BWindow &locked) {
              auto *button = dynamic_cast<BButton *>(locked.FindView("save collection"));
              auto *menu = ShelfMenu(locked, "Collections");
              auto *item = menu ? menu->FindItem("Save current Shelf...") : nullptr;
              return button && !button->IsHidden() && !button->IsEnabled() &&
                     item && !item->IsEnabled();
            });
          }), "empty Shelf keeps Save visible and disables both save controls");
    fs::create_directory(movedFolder);
    const auto moved = movedFolder / "renamed";
    fs::rename(original, moved);
    Check(Menu(window, "Load", "Dinner") &&
              Until([&] { return Status(window, "Loaded"); }) &&
              Until([&] { return SelectMissing(window); }),
          "load named collection and render its missing member");

    Check(Until([&] { return Click(window, "Relink..."); }) &&
              Until([&] { return PickerVisible(app); }),
          "select missing row and open its relink picker");
    const auto extra = fixture.root / "extra";
    std::ofstream(extra) << "extra";
    shelf->Add({extra.string()});
    Check(SubmitPicker(messenger, 1, selected) &&
              Until([&] { return Status(window, "The Shelf changed."); }) &&
              shelf->Snapshot().entries[0].path == original.string(),
          "refuse a picker callback for a stale Shelf revision");

    Check(Until([&] { return Click(window, "Relink..."); }) &&
              Until([&] { return PickerVisible(app); }) &&
              SubmitPicker(messenger, 2, selected) &&
              Until([&] { return Alert(app, 0); }) &&
              Until([&] { return NoAlerts(app); }) &&
              shelf->Snapshot().entries[0].path == original.string(),
          "cancel explicit relink without replacing the reference");
    Check(Until([&] { return Click(window, "Relink..."); }) &&
              Until([&] { return PickerVisible(app); }) &&
              SubmitPicker(messenger, 3, selected) &&
              Until([&] { return Alert(app, 1); }) &&
              Until([&] { return Status(window, "Reference relinked."); }) &&
              shelf->Snapshot().entries[0].path == selected.string() &&
              fs::exists(moved) && fs::exists(selected),
          "confirm relink explicitly without modifying either file");
    Check(ShelfCollections::Load(store).Find("Dinner")->entries[0].path ==
              original.string(),
          "relink does not silently overwrite the saved collection");
    messenger.SendMessage(B_QUIT_REQUESTED);
    Check(Until([&] { return !messenger.IsValid(); }), "close Shelf window");

    // The model outlives the Shelf window. Reopening must resolve saved
    // references again rather than displaying the last cached "Ready" state.
    fs::rename(moved, original);
    const auto collection = ShelfCollections::Load(store);
    shelf->Load(collection.Find("Dinner")->entries, shelf->Snapshot().revision);
    const auto renamed = fixture.root / "renamed-while-closed";
    fs::rename(original, renamed);
    const auto concurrentReference = renamed.string() + ".extra";
    std::ofstream(concurrentReference) << "added during lookup";
    changeDuringLookup.store(shelf.get());
    OpenShelfWindow({}, shelf, messenger, BRect(50, 50, 590, 450), store);
    Check(Until([&] { return Status(app.WindowAt(0), "The Shelf changed during lookup."); }),
          "discarded reference lookup is not reported as a successful refresh");
    const auto raced = shelf->Snapshot();
    Check(raced.entries.size() == 2 && raced.entries[0].path == original.string() &&
              raced.entries[1].path == concurrentReference, "old lookup cannot overwrite the newer Shelf");
    Check(Click(app.WindowAt(0), "Refresh"), "retry the lookup on the current Shelf");
    Check(Until([&] {
            const auto restored = shelf->Snapshot();
            return Status(app.WindowAt(0), "Shelf refreshed.") && restored.entries.size() == 2 &&
                   restored.entries[1].path == concurrentReference && restored.entries[0].path == renamed.string() &&
                   restored.entries[0].State() == ShelfState::Ready;
          }), "reopening Shelf resolves a rename while its window was closed");
    messenger.SendMessage(B_QUIT_REQUESTED);
    Check(Until([&] { return !messenger.IsValid(); }), "close reopened Shelf");
    CheckSwapSelection(app, fixture.root);
    CheckSharedCollections(app, fixture.root);
  } catch (const std::exception &e) {
    std::cerr << "FAIL " << e.what() << '\n';
    return 1;
  }
  return 0;
}
