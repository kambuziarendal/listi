// SPDX-License-Identifier: MIT
#include "Common.h"
#include "MainWindow.h"
#include "Pane.h"
#include "PanelTools.h"
#include "TerminalPanel.h"
#include "Trash.h"
#include "WindowKeyFilter.h"
#include <Application.h>
#include <Button.h>
#include <MenuBar.h>
#include <MenuItem.h>
#include <StringView.h>
#include <TextControl.h>
#include <TextView.h>
#include <Window.h>
#include <array>
#include <cassert>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>

namespace {
namespace fs = std::filesystem;
using namespace Listi;

struct Fixture {
  fs::path root;
  Fixture() {
    char path[] = "/boot/home/listi-commander-XXXXXX";
    assert(mkdtemp(path));
    root = path;
  }
  ~Fixture() {
    std::error_code ignored;
    fs::remove_all(root, ignored);
  }
};

template <class F> bool Await(F condition) {
  const auto deadline = system_time() + 6000000;
  do {
    if (condition())
      return true;
    snooze(10000);
  } while (system_time() < deadline);
  return false;
}

template <class F> bool WithWindow(BWindow &window, F action) {
  if (!window.Lock())
    return false;
  const bool result = action();
  window.Unlock();
  return result;
}

void Check(bool condition, const char *label) {
  std::cout << (condition ? "PASS " : "FAIL ") << label << std::endl;
  if (!condition)
    throw std::runtime_error(label);
}

bool Key(BWindow &window, int32 functionKey, int32 modifiers = 0,
         int32 repeat = 0) {
  auto *target = window.CurrentFocus();
  BMessage key(B_KEY_DOWN);
  const char bytes[] = {B_FUNCTION_KEY, 0};
  key.AddString("bytes", bytes);
  key.AddInt32("key", functionKey);
  key.AddInt32("modifiers", modifiers);
  if (repeat)
    key.AddInt32("be:key_repeat", repeat);
  return target && window.PostMessage(&key, target) == B_OK;
}

// The keypad decimal has the same raw character as forward Delete on
// Haiku's US keymap, but can deliver ".". Match what the input server sent.
bool DeleteKey(BWindow &window, int32 modifiers = 0, int32 repeat = 0, bool decimal = false) {
  auto *target = window.CurrentFocus();
  const char bytes[] = {decimal ? '.' : char(B_DELETE), 0};
  BMessage key(B_KEY_DOWN);
  key.AddString("bytes", bytes);
  key.AddInt8("byte", bytes[0]);
  key.AddInt32("key", decimal ? 0x65 : 0x34);
  key.AddInt32("raw_char", B_DELETE);
  key.AddInt32("modifiers", modifiers);
  if (repeat) key.AddInt32("be:key_repeat", repeat);
  return target && window.PostMessage(&key, target) == B_OK;
}

std::string Read(const fs::path &path) {
  std::ifstream file(path);
  return {std::istreambuf_iterator<char>(file), {}};
}

bool PromptContains(BWindow &window, const std::string &expected) {
  auto *question = dynamic_cast<BTextView *>(window.FindView("question"));
  return question && !question->IsHidden() && std::string(question->Text()).find(expected) != std::string::npos;
}

BButton *FindButton(BView &view, const char *label) {
  if (auto *button = dynamic_cast<BButton *>(&view))
    return std::strcmp(button->Label(), label) == 0 ? button : nullptr;
  for (int32 i = 0; i < view.CountChildren(); ++i)
    if (auto *button = FindButton(*view.ChildAt(i), label))
      return button;
  return nullptr;
}

bool Click(BWindow &window, const char *label) {
  auto *question = window.FindView("question");
  auto *button = question ? FindButton(*question->Parent(), label) : nullptr;
  return button && !button->IsHidden() && button->IsEnabled() &&
         button->Invoke() == B_OK;
}
} // namespace

int main() {
  BApplication app("application/x-vnd.Listi-CommanderKeysTest");
  try {
    Fixture fixture;
    const auto leftPath = fixture.root / "left", rightPath = fixture.root / "right";
    fs::create_directory(leftPath);
    fs::create_directory(rightPath);
    const auto trashName = fixture.root.filename().string() + "-trash.txt";
    std::ofstream(leftPath / trashName) << "trash payload";
    std::ofstream(leftPath / "copy.txt") << "copy payload";
    std::ofstream(rightPath / "move.txt") << "move payload";
    std::ofstream(rightPath / "delete-me.txt") << "disposable";
    const auto trash = Listi::TrashDirectory((leftPath / trashName).string(), true);
    const auto trashed = fs::path(trash) / trashName;

    Preferences prefs;
    prefs.workspace = Workspace::tviskipt;
    auto *window = CreateMainWindow(prefs, {}, {}, false, {}, false);
    auto &left = static_cast<Listi::PanelTools *>(
        window->FindView("first panel tools"))->Files();
    auto &right = static_cast<Listi::PanelTools *>(
        window->FindView("second panel tools"))->Files();
    left.Navigate(leftPath.c_str());
    right.Navigate(rightPath.c_str());
    window->Show();
    auto with = [&](auto action) { return WithWindow(*window, action); };
    auto expectedLeft = leftPath, expectedRight = rightPath;
    auto ready = [&] {
      return !left.IsScanning() && left.LocationValid() && expectedLeft == left.Path() &&
             !right.IsScanning() && right.LocationValid() && expectedRight == right.Path();
    };
    // A completed job can still have a coalesced directory-monitor refresh
    // pending. Wait for the displayed generations to settle before the next
    // synthetic key, just as a user waits for the refreshed file rows.
    auto whenReady = [&](auto action) {
      std::array<int64, 2> previous{-1, -1};
      bigtime_t steadySince = system_time();
      return Await([&] {
        return with([&] {
          const std::array<int64, 2> revision{left.SelectionRevision(),
                                              right.SelectionRevision()};
          if (!ready() || revision != previous) {
            previous = revision;
            steadySince = system_time();
            return false;
          }
          return system_time() - steadySince >= 400000 && action();
        });
      });
    };
    auto completed = [&](const char *summary) {
      return with([&] {
        auto *status = dynamic_cast<BStringView *>(window->FindView("summary"));
        return status && std::strcmp(status->Text(), summary) == 0;
      });
    };
    auto select = [&](Pane &pane, const std::string &leaf) {
      pane.Select(0);
      if (pane.MatchPattern(leaf.c_str(), true) != 1)
        return false;
      pane.FocusList();
      const auto paths = pane.Selected();
      return paths.size() == 1 && fs::path(paths.front()).filename() == leaf;
    };
    auto invoke = [&](uint32 action) {
      window->MenusBeginning();
      auto *item = static_cast<BMenuBar *>(window->FindView("menu"))->FindItem(action);
      return item && item->IsEnabled() && static_cast<BInvoker *>(item)->Invoke() == B_OK;
    };
    // A synchronous reply queued behind the keystrokes makes negative checks
    // observe the window after its actual key filter has run.
    auto barrier = [&] {
      BMessage request(B_GET_SUPPORTED_SUITES), reply;
      return BMessenger(window).SendMessage(&request, &reply,
                                           1000000, 1000000) == B_OK;
    };
    Check(Await([&] { return with(ready); }), "load the disposable file panes");
    Check(with([&] {
            return select(left, "copy.txt") && Key(*window, B_F5_KEY) &&
                   Key(*window, B_F7_KEY);
          }) && barrier() && with([&] { return !window->FindView("question"); }) &&
          !fs::exists(rightPath / "copy.txt") && !fs::exists(leftPath / "New folder"),
          "function keys never trigger file actions on a fresh profile");

    // Delete and Shift+Delete are not function keys and stay bound.
    Check(whenReady([&] {
            return select(left, trashName) && DeleteKey(*window);
          }) && Await([&] { return with([&] {
            return PromptContains(*window, trashName) &&
                   PromptContains(*window, "You can restore from Trash");
          }); }) && with([&] { return Click(*window, "Cancel"); }) &&
          Await([&] { return with([&] {
            // Closing the question posts kInlineClosed, which restores focus
            // after the button is gone. A single queue barrier can precede it.
            return !window->FindView("question") && left.FileListContains(window->CurrentFocus());
          }); }) && Read(leftPath / trashName) == "trash payload" && !fs::exists(trashed),
          "Delete uses the ordinary Trash confirmation; Cancel preserves the selected file");

    // Post to the previously focused list, then switch before the looper can
    // run the key filter. The queued Delete must not capture the new pane.
    Check(with([&] {
            return select(left, trashName) && DeleteKey(*window, B_SHIFT_KEY) &&
                   select(right, "delete-me.txt");
          }) && barrier() && with([&] { return !window->FindView("question"); }) &&
          Read(leftPath / trashName) == "trash payload" && Read(rightPath / "delete-me.txt") == "disposable",
          "a queued Shift+Delete for a no-longer-focused list does not target either selection");

    auto offerPermanentDelete = [&] {
      return whenReady([&] {
        return select(right, "delete-me.txt") && DeleteKey(*window, B_SHIFT_KEY);
      }) && Await([&] { return with([&] {
        return PromptContains(*window, "delete-me.txt") &&
               PromptContains(*window, "This cannot be undone.");
      }); });
    };
    Check(offerPermanentDelete() && with([&] { return Click(*window, "Cancel"); }) &&
          barrier() && Read(rightPath / "delete-me.txt") == "disposable",
          "Shift+Delete uses the ordinary irreversible confirmation; Cancel keeps the file");
    Check(offerPermanentDelete() && with([&] {
            return select(left, trashName) && DeleteKey(*window);
          }) && barrier() && with([&] {
            return PromptContains(*window, "delete-me.txt") && Click(*window, "Delete permanently");
          }) && Await([&] { return completed("Delete: 1 completed, 0 skipped, 0 errors"); }) &&
          !fs::exists(rightPath / "delete-me.txt") && Read(leftPath / trashName) == "trash payload" &&
          Read(rightPath / "move.txt") == "move payload",
          "a second key cannot replace a pending decision; confirmation affects only its frozen file");

    Check(whenReady([&] {
            if (!select(left, trashName)) return false;
            for (int32 modifier : {B_COMMAND_KEY, B_CONTROL_KEY, B_OPTION_KEY, B_MENU_KEY})
              if (!DeleteKey(*window, modifier) || !DeleteKey(*window, modifier | B_SHIFT_KEY))
                return false;
            return DeleteKey(*window, 0, 2) && DeleteKey(*window, B_SHIFT_KEY, 2) &&
                   DeleteKey(*window, B_NUM_LOCK, 0, true);
          }) && barrier() && with([&] { return !window->FindView("question"); }) &&
          Read(leftPath / trashName) == "trash payload",
          "other modifiers, autorepeat and a keypad decimal do not trigger removal");
    Check(with([&] {
            left.Select(0);
            left.FocusList();
            return left.Selected().empty() && DeleteKey(*window) && DeleteKey(*window, B_SHIFT_KEY);
          }) && barrier() && with([&] { return !window->FindView("question"); }),
          "no file selection means no deletion question");

    Check(with([&] {
            if (!select(left, trashName)) return false;
            auto *field = dynamic_cast<BTextControl *>(left.FindView("path"));
            if (!field) return false;
            field->SetText("wxyz");
            field->TextView()->MakeFocus();
            field->TextView()->Select(1, 1);
            return DeleteKey(*window) && DeleteKey(*window, B_SHIFT_KEY);
          }) && barrier() && with([&] {
            auto *field = static_cast<BTextControl *>(left.FindView("path"));
            const bool edited = !strcmp(field->Text(), "wz");
            field->SetText(leftPath.c_str());
            return edited && !window->FindView("question");
          }) && Read(leftPath / trashName) == "trash payload",
          "both delete keys edit path text without touching the selected file");

    // Inspect the same eligibility gate used by the filter. Never dispatch a
    // destructive command to a real mounted volume, even as a negative test.
    Check(with([&] { left.Navigate("@disks"); return true; }) && Await([&] { return with([&] {
      if (left.IsScanning() || !left.LocationValid() || strcmp(left.Path(), "@disks")) return false;
      left.FocusList();
      left.Select(1);
      auto *focus = window->CurrentFocus();
      return left.LastSelectionSummary().selected > 0 && left.FileListContains(focus) &&
             !WindowKeyFilter::CanUseDeleteShortcut(kDelete, focus) &&
             !WindowKeyFilter::CanUseDeleteShortcut(kPermanentDelete, focus);
    }); }), "selected Disks rows are not file deletion targets");
    Check(with([&] { left.Navigate(leftPath.c_str()); return true; }) && Await([&] { return with(ready); }),
          "return from Disks to the disposable directory");

    BMessage setting(kSharedPreferences);
    setting.AddBool("commanderKeys", true);
    Check(window->PostMessage(&setting) == B_OK && barrier() && with([&] {
            auto *filter = dynamic_cast<BTextControl *>(left.FindView("filter"));
            if (!filter)
              return false;
            filter->TextView()->MakeFocus();
            return Key(*window, B_F7_KEY);
          }) && barrier() && with([&] { return !window->FindView("question"); }),
          "function keys in the filter retain text focus and cannot open actions");

    Check(with([&] {
            left.FocusList();
            return Key(*window, B_F7_KEY, B_SHIFT_KEY) &&
                   Key(*window, B_F7_KEY, B_CONTROL_KEY) &&
                   Key(*window, B_F7_KEY, B_COMMAND_KEY) &&
                   Key(*window, B_F7_KEY, B_OPTION_KEY) &&
                   Key(*window, B_F7_KEY, 0, 2);
          }) && barrier() && with([&] { return !window->FindView("question"); }),
          "modified and repeated keys do not start Commander actions");

    Check(with([&] {
            left.Select(0);
            left.FocusList();
            return left.Selected().empty() && Key(*window, B_F5_KEY) &&
                   Key(*window, B_F8_KEY);
          }) && barrier() && with([&] { return !window->FindView("question"); }) &&
          !fs::exists(rightPath / "copy.txt") &&
          Read(leftPath / trashName) == "trash payload",
          "empty selection cannot copy or trash files");
    Check(with([&] {
            return select(left, "copy.txt") && Key(*window, B_F5_KEY) &&
                   Key(*window, B_F6_KEY) && Key(*window, B_F7_KEY) && Key(*window, B_F8_KEY);
          }) && barrier() && with([&] { return !window->FindView("question"); }) &&
          Read(leftPath / "copy.txt") == "copy payload" && !fs::exists(rightPath / "copy.txt"),
          "an old enabled preference cannot copy, move, prompt or trash the selected file");
    Check(with([&] { return select(left, "copy.txt") && invoke(kCopy); }) &&
          Await([&] { return completed("Copy: 1 completed, 0 skipped, 0 errors"); }) &&
          Read(rightPath / "copy.txt") == "copy payload" &&
          Read(leftPath / "copy.txt") == "copy payload",
          "Files > Copy copies from the focused file list and preserves the original");
    const std::string moveSummary =
        "Move: 1 completed, 0 skipped, 0 errors\nHistorical local move. Destination folder: " +
        leftPath.string() +
        "\nSelected entries: 1. Source and destination have not been checked again.";
    Check(whenReady([&] { return select(right, "move.txt") && invoke(kMove); }) &&
          Await([&] { return completed(moveSummary.c_str()); }) &&
          !fs::exists(rightPath / "move.txt") && Read(leftPath / "move.txt") == "move payload",
          "Move follows the focused right file list and moves into the left folder");

    Check(whenReady([&] {
            right.FocusList();
            return invoke(kMkdir);
          }) && Await([&] {
            return with([&] {
              return PromptContains(*window, "Create in: " + rightPath.string());
            });
          }) && !fs::exists(rightPath / "New folder"),
          "New folder uses the normal new-folder prompt without an early write");
    Check(with([&] {
            return select(left, trashName) && Key(*window, B_F8_KEY);
          }) && barrier() && with([&] {
            return PromptContains(*window, "Create in: " + rightPath.string());
          }) && Read(leftPath / trashName) == "trash payload",
          "an open folder prompt cannot be replaced or accepted with another file shortcut");
    Check(with([&] {
            auto *prompt = window->FindView("question")->Parent();
            for (int32 i = 0; i < prompt->CountChildren(); ++i)
              if (auto *name = dynamic_cast<BTextControl *>(prompt->ChildAt(i))) {
                name->SetText("commander folder");
                return Click(*window, "Create folder");
              }
            return false;
          }) && Await([&] { return completed("Create directory: 1 completed, 0 skipped, 0 errors"); }) &&
          fs::is_directory(rightPath / "commander folder") &&
          !fs::exists(leftPath / "commander folder"),
          "confirming New folder creates only the requested directory");

    auto showTrash = [&] {
      return whenReady([&] {
        return select(left, trashName) && invoke(kDelete);
      }) && Await([&] {
        return with([&] { return PromptContains(*window, "You can restore from Trash"); });
      });
    };
    Check(showTrash() && Read(leftPath / trashName) == "trash payload" &&
          with([&] { return Click(*window, "Cancel"); }) && barrier() &&
          Read(leftPath / trashName) == "trash payload" && !fs::exists(trashed),
          "Move to Trash opens the ordinary reversible confirmation; Cancel leaves the file put");
    Check(showTrash() && with([&] { return Click(*window, "Move to Trash"); }) &&
          Await([&] { return completed("Move to Trash: 1 completed, 0 skipped, 0 errors"); }) &&
          !fs::exists(leftPath / trashName) && Read(trashed) == "trash payload",
          "accepting Move to Trash moves the exact file to Trash without deleting its data");
    Check(Listi::RestoreFromTrash(trashed.string()) == (leftPath / trashName).string(),
          "restore only the disposable Trash fixture");

    const auto terminalReady = leftPath / "terminal-ready";
    const auto terminalBytes = leftPath / "terminal-bytes";
    Listi::TerminalPanel *terminal = nullptr;
    Check(window->PostMessage(Listi::kLeftCLI) == B_OK && Await([&] {
            return with([&] {
              terminal = dynamic_cast<Listi::TerminalPanel *>(
                  window->FindView(Listi::TerminalName(0)));
              return terminal && terminal->Active() && terminal->HasFocus();
            });
          }), "focus the normal docked terminal with a legacy setting");
    Check(with([&] {
            auto *screen = terminal->FindView("terminal screen");
            BMessage command(B_KEY_DOWN), enter(B_KEY_DOWN);
            command.AddString("bytes", "stty raw -echo; printf ready > terminal-ready; "
                                       "dd bs=1 count=20 of=terminal-bytes 2>/dev/null; stty sane");
            enter.AddString("bytes", "\n");
            return screen && window->PostMessage(&command, screen) == B_OK &&
                   window->PostMessage(&enter, screen) == B_OK;
          }) && Await([&] { return Read(terminalReady) == "ready"; }) &&
          with([&] { return terminal->HasFocus() && Key(*window, B_F8_KEY); }) &&
          Await([&] { return Read(terminalBytes) == "\x1b[19~"; }) &&
          with([&] {
            BMessage disabled(kSharedPreferences);
            disabled.AddBool("commanderKeys", false);
            window->MessageReceived(&disabled);
            return terminal->HasFocus() && Key(*window, B_F12_KEY);
          }) && Await([&] { return Read(terminalBytes) == "\x1b[19~\x1b[24~"; }) &&
          with([&] { return terminal->HasFocus() && DeleteKey(*window) &&
                            DeleteKey(*window, B_SHIFT_KEY); }) &&
          Await([&] { return Read(terminalBytes) == "\x1b[19~\x1b[24~\x1b[3~\x1b[3;2~"; }) &&
          with([&] { return !window->FindView("question"); }) &&
          Read(leftPath / trashName) == "trash payload",
          "F8, F12, Delete and Shift+Delete reach the terminal child without invoking Listi actions");
    Check(with([&] {
            window->MessageReceived(&setting);
            BMessage close(Listi::kCloseTerminal);
            close.AddInt64("terminal placement", terminal->Placement());
            window->MessageReceived(&close);
            return terminal->IsHidden() && !terminal->Active();
          }), "close the test terminal");

    Check(with([&] {
            BMessage workspace(kWorkspace);
            workspace.AddInt32("workspace", int32(Workspace::einn));
            window->MessageReceived(&workspace);
            auto *copy = static_cast<BMenuBar *>(window->FindView("menu"))->FindItem(kCopy);
            if (!copy || copy->IsEnabled())
              return false;
            auto &visible = left.IsHidden() ? right : left;
            return select(visible, &visible == &left ? "move.txt" : "commander folder") &&
                   Key(*window, B_F5_KEY) && Key(*window, B_F6_KEY);
          }) && barrier() && !fs::exists(rightPath / "move.txt") &&
          Read(leftPath / "move.txt") == "move payload" &&
          !fs::exists(leftPath / "commander folder") &&
          fs::is_directory(rightPath / "commander folder") &&
          with([&] { return !window->FindView("question"); }),
          "disabled single-pane transfer shortcuts cannot enqueue a write");

    const auto empty = fixture.root / "empty";
    fs::create_directory(empty);
    auto &active = left.IsHidden() ? right : left;
    (&active == &left ? expectedLeft : expectedRight) = empty;
    Check(with([&] {
      active.Navigate(empty.c_str());
      return true;
    }) && Await([&] { return with([&] {
      return !active.IsScanning() && active.LocationValid() && active.Path() == empty.string();
    }); }), "open an empty local folder for the counter");
    auto nameField = [&]() -> BTextControl * {
      auto *question = window->FindView("question");
      if (question)
        for (int32 i = 0; i < question->Parent()->CountChildren(); ++i)
          if (auto *field = dynamic_cast<BTextControl *>(question->Parent()->ChildAt(i)))
            return field;
      return nullptr;
    };
    auto offer = [&](const char *expected) {
      auto *menu = static_cast<BMenuBar *>(window->FindView("menu"));
      auto *item = menu->FindItem(kMkdir);
      // The worker can publish the directory before the pane finishes its
      // monitor refresh. Invoke exactly once, when the actual command is enabled.
      bool offered = whenReady([&] {
        if (!item->IsEnabled() || window->FindView("question"))
          return false;
        active.FocusList();
        return invoke(kMkdir);
      }) && Await([&] { return with([&] {
        auto *field = nameField();
        return field && !strcmp(field->Text(), expected) &&
               PromptContains(*window, "Create in: " + empty.string());
      }); });
      if (!offered) with([&] {
        fprintf(stderr, "Files > New folder: expected=%s actual=%s folder=%s enabled=%d scanning=%d selected=%zu\n",
                expected, nameField() ? nameField()->Text() : "(no prompt)",
                active.Path(), item->IsEnabled(), active.IsScanning(), active.Selected().size());
        return true;
      });
      return offered;
    };
    Check(offer("New folder") && fs::is_empty(empty) &&
          with([&] { return Click(*window, "Create folder"); }) &&
          Await([&] { return fs::is_directory(empty / "New folder"); }),
          "Files > New folder offers the base name in an empty folder and creates it only on confirmation");
    std::ofstream(empty / "New folder 2") << "occupied";
    fs::create_symlink("absent", empty / "New folder 3");
    fs::create_directory(empty / "New folder 5"); // A gap, not highest plus one.
    Check(offer("New folder 4"), "New folder skips a directory, a file and a dangling link");
    std::ofstream(empty / "New folder 4") << "concurrent";
    Check(with([&] { return Click(*window, "Create folder"); }) &&
          Await([&] { return with([&] {
            auto *hint = dynamic_cast<BStringView *>(window->FindView("name hint"));
            auto *field = nameField();
            return hint && strstr(hint->Text(), "already exists") && field &&
                   !strcmp(field->Text(), "New folder 4");
          }); }) && !fs::exists(empty / "New folder 6"),
          "late collision leaves the exact choice editable and reports it without allocating a different name");
    Check(with([&] {
      nameField()->SetText("Project 007");
      return Click(*window, "Create folder");
    }) && Await([&] { return fs::is_directory(empty / "Project 007"); }) &&
          fs::is_directory(empty / "New folder") && Read(empty / "New folder 2") == "occupied" &&
          fs::read_symlink(empty / "New folder 3") == "absent" &&
          Read(empty / "New folder 4") == "concurrent" && fs::is_empty(empty / "New folder 5") &&
          !fs::exists(empty / "New folder 6"),
          "edited name is created verbatim; all original entries and competing bytes survive");
    Check(offer("New folder 6") && with([&] { return Click(*window, "Create folder"); }) &&
          Await([&] { return fs::is_directory(empty / "New folder 6"); }),
          "confirming the next numbered suggestion creates exactly that directory");
    Check(window->Lock(), "close the disposable Commander browser");
    window->Quit();
    return 0;
  } catch (const std::exception &error) {
    std::cerr << error.what() << std::endl;
    return 1;
  }
}
