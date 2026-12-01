// SPDX-License-Identifier: MIT
#include "TerminalDock.h"
#include "Common.h"

#include <Alert.h>
#include <Application.h>
#include <Button.h>
#include <Clipboard.h>
#include <Layout.h>
#include <LayoutBuilder.h>
#include <GroupLayout.h>
#include <OS.h>
#include <SplitView.h>
#include <StringView.h>
#include <TextView.h>
#include <Window.h>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <stdexcept>

using namespace Listi;
namespace fs = std::filesystem;
namespace {

struct Fixture {
  fs::path path;
  Fixture() {
    char directory[] = "/tmp/Listi-terminal-dock-XXXXXX";
    const char *created = mkdtemp(directory);
    if (!created)
      throw std::runtime_error("Could not create terminal fixture.");
    path = fs::canonical(created);
  }
  ~Fixture() {
    std::error_code error;
    fs::remove_all(path, error);
  }
};

class ClipboardFixture {
public:
  ClipboardFixture() {
    if (!be_clipboard->Lock())
      throw std::runtime_error("Could not lock test clipboard.");
    previous = *be_clipboard->Data();
    be_clipboard->Clear();
    // Ignore an overlong printable character while preserving valid UTF-8.
    constexpr char pasted[] = "cont" "\xe0\x81\x81" "inuéd";
    auto status = be_clipboard->Data()->AddData(
        "text/plain", B_MIME_TYPE, pasted, sizeof(pasted) - 1);
    if (status == B_OK)
      status = be_clipboard->Commit(true);
    sequence = be_clipboard->SystemCount();
    be_clipboard->Unlock();
    if (status != B_OK)
      throw std::runtime_error("Could not seed test clipboard.");
  }
  ~ClipboardFixture() {
    if (be_clipboard->Lock()) {
      if (be_clipboard->SystemCount() == sequence) {
        *be_clipboard->Data() = previous;
        be_clipboard->Commit(true);
      }
      be_clipboard->Unlock();
    }
  }

  std::string CopyCells(BView &screen, int endRow = 0, int endCol = 2) {
    const auto width = std::ceil(screen.StringWidth("M"));
    font_height metrics;
    screen.GetFontHeight(&metrics);
    const auto height = std::ceil(std::ceil(metrics.ascent) + metrics.descent + metrics.leading);
    const BPoint first(6, 6), third(6 + endCol * width, 6 + endRow * height);
    screen.MouseDown(first);
    screen.MouseMoved(third, B_INSIDE_VIEW, nullptr);
    screen.MouseUp(third);
    return CopySelection(screen);
  }

  std::string CopySelection(BView &screen) {
    BMessage copy(B_COPY);
    screen.MessageReceived(&copy);
    if (!be_clipboard->Lock())
      return {};
    const void *data;
    ssize_t size;
    std::string result;
    if (be_clipboard->Data()->FindData("text/plain", B_MIME_TYPE, &data, &size) == B_OK)
      result.assign(static_cast<const char *>(data), size);
    sequence = be_clipboard->SystemCount();
    be_clipboard->Unlock();
    return result;
  }

  bool SetText(const std::string &text) {
    if (!be_clipboard->Lock())
      return false;
    be_clipboard->Clear();
    const bool ok = be_clipboard->Data()->AddData(
        "text/plain", B_MIME_TYPE, text.data(), text.size()) == B_OK &&
        be_clipboard->Commit(true) == B_OK;
    sequence = be_clipboard->SystemCount();
    be_clipboard->Unlock();
    return ok;
  }

private:
  BMessage previous;
  uint32 sequence;
};

class Owner : public BWindow {
public:
  Owner() : BWindow(BRect(35, 55, 850, 620), "Terminal dock test",
                    B_TITLED_WINDOW, B_AUTO_UPDATE_SIZE_LIMITS),
            split(new BSplitView(B_VERTICAL, 6)) {
    auto *workspace = new BGroupView(B_HORIZONTAL, 6);
    auto *left = new BGroupView("left lister", B_VERTICAL);
    auto *right = new BGroupView("right lister", B_VERTICAL);
    workspace->GroupLayout()->AddView(left);
    workspace->GroupLayout()->AddView(right);
    workspace->SetName("file panels");
    dock = std::make_unique<TerminalDock>(split, workspace, *left, *right, BMessenger(this));
    AddChild(split);
    split->ResizeTo(Bounds().Width(), Bounds().Height());
  }

  TerminalPanel *Start(const fs::path &path, int lister = 0) {
    const BMessage open(lister == 0 ? kLeftCLI : kRightCLI);
    dock->Open(open, lister, path.c_str(), 100 + lister, "Tab 1: work");
    auto *panel = dock->Docked(lister);
    return panel && panel->Active() ? panel : nullptr;
  }

  bool RejectStaleRestart(const fs::path &otherPath) {
    auto *panel = dock->Docked(0);
    const auto session = panel->SessionId();
    const auto folder = panel->StartFolder();
    auto prompt = dock->Open(BMessage(kTerminal), 0, otherPath.c_str(), 111, "Tab 2: other");
    if (!prompt || prompt->accepted.GetInt64("session", -1) != session ||
        prompt->accepted.GetInt64("terminal placement", -1) != panel->Placement() ||
        std::string(prompt->accepted.GetString("folder", "")) != otherPath)
      return false;
    dock->Open(prompt->accepted, 0, otherPath.c_str(), 222, "Tab 3: changed");
    if (panel->SessionId() != session ||
        prompt->accepted.ReplaceInt64("terminal placement", -1) != B_OK)
      return false;
    return !dock->Open(prompt->accepted, 0, otherPath.c_str(), 111, "Tab 2: other") &&
           panel->Active() && panel->StartFolder() == folder &&
           panel->SessionId() == session;
  }

  bool ConfirmRestart(const fs::path &target, int lister, bool removeTarget) {
    auto *panel = dock->Docked(lister);
    const auto session = panel->SessionId();
    const auto original = panel->StartFolder();
    auto prompt = dock->Open(BMessage(kTerminal), lister, target.c_str(), 100 + lister, "Tab 1: work");
    if (!prompt || (removeTarget && !fs::remove(target)))
      return false;
    dock->Open(prompt->accepted, lister, target.c_str(), 100 + lister, "Tab 1: work");
    return panel->Active() &&
           panel->SessionId() == session + (removeTarget ? 0 : 1) &&
           panel->StartFolder() == (removeTarget ? original : target.string());
  }

  void SetPositionAvailable(bool available) { dock->SetPositionAvailable(available); }

  bool CheckPositionTransitions(TerminalPanel &panel) {
    auto *button = dynamic_cast<BButton *>(panel.FindView("terminal position"));
    if (!button || !button->IsHidden())
      return false;
    const BMessage queued(*button->Message());
    SetPositionAvailable(true);
    if (button->IsHidden() || !dock->Move(panel.Placement()) || !DockIs(B_HORIZONTAL, 0))
      return false;
    SetPositionAvailable(false);
    dock->ApplyPlacement(queued);
    if (!DockIs(B_VERTICAL, 0))
      return false;
    dock->ApplyPlacement(BMessage(kTerminalAbove));
    for (const auto command : {kTerminalBeside, kTerminalLeft}) {
      dock->ApplyPlacement(BMessage(command));
      if (!DockIs(B_VERTICAL, 1))
        return false;
    }
    if (!button->IsHidden() || dock->OpenPlacement(1) || !panel.Active())
      return false;
    dock->ApplyPlacement(BMessage(kTerminalBelow));
    SetPositionAvailable(true);
    return !button->IsHidden() && DockIs(B_VERTICAL, 0);
  }

  bool DockIs(orientation direction, int32 workspaceIndex) const {
    return split->Orientation() == direction &&
           split->GetLayout()->IndexOfView(FindView("file panels")) ==
               workspaceIndex;
  }

  void RenameTab(int lister, const char *label) { dock->UpdateTabLabel(lister, label); }

  bool CheckOwnerLabel(int lister) {
    auto *panel = dock->Docked(lister);
    if (!panel || dock->OpenPlacement(lister, 999) ||
        dock->OpenPlacement(lister, 100 + lister) != panel->Placement())
      return false;
    auto *label = dynamic_cast<BStringView *>(panel->FindView("terminal location"));
    dock->UpdateTabLabel(lister, "Tab 2: renamed");
    if (!label || std::string(label->Text()).find("Tab 2: renamed") == std::string::npos)
      return false;
    dock->UpdateTabLabel(lister, "");
    if (std::string(label->Text()).find("Tab 2: renamed (closed)") == std::string::npos)
      return false;
    dock->UpdateTabLabel(lister, "Tab 1: work");
    return true;
  }

  bool MoveWithinWindow(int source, int target, TerminalPanel *expected, int64 tabId) {
    const auto token = dock->OpenPlacement(source, tabId);
    return token && dock->TransferTo(token, *dock, target) &&
        dock->Docked(target) == expected && dock->OpenPlacement(target, tabId) &&
        !dock->OpenPlacement(source) && expected->Active();
  }

  bool TransferRightCLI(Owner &destination) {
    const auto token = dock->OpenPlacement(1);
    return token && dock->TransferTo(token, *destination.dock) &&
           !dock->TransferTo(token, *destination.dock);
  }

  bool StartFloating(const fs::path &path) {
    auto *panel = Start(path);
    return panel && dock->Float(panel->Placement());
  }

  void MessageReceived(BMessage *message) override {
    switch (message->what) {
    case kToggleTerminalSide:
    case kFloatTerminal:
    case kDockTerminal:
      dock->ApplyPlacement(*message);
      return;
    case kCloseTerminal:
      dock->Close(message->GetInt64("terminal placement", -1));
      return;
    default:
      BWindow::MessageReceived(message);
    }
  }

private:
  BSplitView *split;
  std::unique_ptr<TerminalDock> dock;
};

void Check(bool success, const char *label) {
  if (!success)
    throw std::runtime_error(label);
  std::cout << "PASS " << label << std::endl;
}

template <typename CheckState> bool Until(CheckState ready) {
  const bigtime_t deadline = system_time() + 5000000;
  do {
    if (ready())
      return true;
    snooze(20000);
  } while (system_time() < deadline);
  return false;
}

template <typename ReadWindow>
bool WithWindow(const BMessenger &target, ReadWindow read) {
  // PTY polling and app_server synchronization can hold the window lock
  // through several poll intervals. Allow a one-shot interaction to acquire
  // the lock without reissuing the interaction itself.
  if (target.LockTargetWithTimeout(1000000) != B_OK)
    return false;
  BLooper *looper;
  target.Target(&looper);
  const bool result = read(*static_cast<BWindow *>(looper));
  looper->Unlock();
  return result;
}

BButton *Button(BView *view, const char *label) {
  if (auto *button = dynamic_cast<BButton *>(view);
      button && button->Label() && !std::strcmp(button->Label(), label))
    return button;
  for (int32 i = 0; i < view->CountChildren(); ++i)
    if (auto *button = Button(view->ChildAt(i), label))
      return button;
  return nullptr;
}

bool Click(const BMessenger &target, const char *label,
           BMessage *capture = nullptr, int lister = 0) {
  return WithWindow(target, [&](BWindow &window) {
    auto *panel = window.FindView(TerminalName(lister));
    auto *button = panel ? Button(panel, label) : nullptr;
    if (!button)
      return false;
    if (capture)
      *capture = *button->Message();
    return button->Invoke() == B_OK;
  });
}

BMessenger Floating(BApplication &app, int lister = 0) {
  for (int32 i = 0; i < app.CountWindows(); ++i) {
    auto *window = app.WindowAt(i);
    if (window && std::string(window->Title()) == std::string(TerminalName(lister)) + " | Tab 1: work")
      return BMessenger(window);
  }
  return {};
}

bool PanelMatches(const BMessenger &target, TerminalPanel *original,
                  int64 session, bool active, int lister = 0) {
  return WithWindow(target, [&](BWindow &window) {
    auto *panel =
        dynamic_cast<TerminalPanel *>(window.FindView(TerminalName(lister)));
    return panel && panel == original && panel->HasFocus() &&
           panel->SessionId() == session && panel->Active() == active;
  });
}

bool Key(const BMessenger &target, const char *bytes, uint32 what = B_KEY_DOWN,
         int32 modifiers = 0, int lister = 0) {
  BMessenger toScreen;
  WithWindow(target, [&](BWindow &window) {
    auto *panel = window.FindView(TerminalName(lister));
    if (auto *screen = panel ? panel->FindView("terminal screen") : nullptr)
      toScreen = BMessenger(screen);
    return toScreen.IsValid();
  });
  BMessage key(what);
  key.AddString("bytes", bytes);
  key.AddInt32("raw_char", bytes[0]);
  key.AddInt32("key", 0);
  key.AddInt32("modifiers", modifiers);
  return toScreen.SendMessage(&key) == B_OK;
}

bool Enter(const BMessenger &target, const char *command, int lister = 0) {
  return Key(target, command, B_KEY_DOWN, 0, lister) &&
         Key(target, "\n", B_KEY_DOWN, 0, lister);
}

std::string Read(const fs::path &path) {
  std::ifstream file(path);
  return {std::istreambuf_iterator<char>(file), {}};
}

void CheckPasteLimit(BApplication &app, const fs::path &folder, ClipboardFixture &clipboard) {
  auto *window = new BWindow(BRect(40, 40, 710, 390), "Paste limit test",
                             B_TITLED_WINDOW, B_AUTO_UPDATE_SIZE_LIMITS);
  BMessenger target(window);
  auto *panel = new TerminalPanel(target, 0, 256);
  BLayoutBuilder::Group<>(window, B_VERTICAL).Add(panel);
  window->Show();
  Check(WithWindow(target, [&](BWindow &) {
          panel->Focus();
          return panel->Start(folder.c_str()) == 0;
        }),
        "start a shell with a small input queue");
  Check(Enter(target, "printf '\\033[3J\\033[2J\\033[HOLD\\n'; "
                      "for ((i=0;i<80;i++)); do echo ZZZ; done; "
                      "read -r answer; printf %s \"$answer\" > paste-result") &&
            Until([&] {
              return WithWindow(target, [&](BWindow &) {
                return clipboard.CopyCells(*panel->FindView("terminal screen")) == "ZZZ";
              });
            }), "shell is waiting with a distinct scrollback row");
  Check(WithWindow(target, [&](BWindow &) {
          auto *screen = panel->FindView("terminal screen");
          BMessage page(B_KEY_DOWN);
          const char bytes[] = {B_PAGE_UP, 0};
          page.AddString("bytes", bytes);
          page.AddInt32("modifiers", B_SHIFT_KEY);
          for (int i = 0; i < 80; ++i)
            panel->HandleKey(&page);
          if (clipboard.CopyCells(*screen) != "OLD" ||
              !clipboard.SetText(std::string(300, 'X')))
            return false;
          BMessage paste(B_PASTE);
          screen->MessageReceived(&paste);
          return clipboard.CopySelection(*screen) == "OLD";
        }), "rejected paste preserves the selection and scrolled viewport");
  int notices = 0;
  BMessenger notice;
  for (int i = app.CountWindows() - 1; i >= 0; --i) {
    auto *alert = dynamic_cast<BAlert *>(app.WindowAt(i));
    if (alert && alert->Lock()) {
      if (strstr(alert->TextView()->Text(), "Nothing was pasted")) {
        ++notices;
        notice = BMessenger(alert);
        alert->ButtonAt(0)->Invoke();
      }
      alert->Unlock();
    }
  }
  Check(notices == 1 && Until([&] { return !notice.IsValid(); }),
        "exactly one visible paste rejection");
  Check(WithWindow(target, [&](BWindow &) {
          auto *screen = panel->FindView("terminal screen");
          const float width = std::ceil(screen->StringWidth("M"));
          auto copyDrag = [&](float from, float to) {
            BPoint start(5 + from * width, 6), end(5 + to * width, 6);
            screen->MouseDown(start);
            screen->MouseMoved(end, B_INSIDE_VIEW, nullptr);
            screen->MouseUp(end);
            return clipboard.CopySelection(*screen);
          };
          return clipboard.SetText("sentinel") &&
                 copyDrag(1.2f, 1.2f) == "sentinel" &&
                 copyDrag(1.2f, 1.8f) == "L" &&
                 copyDrag(0.2f, 1.8f) == "OL" &&
                 copyDrag(2.8f, 1.2f) == "LD";
        }), "a click leaves clipboard unchanged; a drag can copy one cell or reverse across two");
  Check(clipboard.SetText("accepted") && Key(target, "v", B_KEY_DOWN, B_COMMAND_KEY) &&
        Key(target, "\n") && Until([&] { return Read(folder / "paste-result") == "accepted"; }),
        "no rejected bytes reach the shell and the next smaller paste arrives intact");
  Check(Enter(target, "printf '\\033[2J\\033[HA界B'; "
                      "while [ ! -f rewrite ]; do sleep .05; done; "
                      "printf '\\033[HAXYZ'; read -r hold") &&
        Until([&] {
          return WithWindow(target, [&](BWindow &) {
            return clipboard.CopyCells(*panel->FindView("terminal screen"), 0, 3) == "A界B";
          });
        }), "terminal displays the wide glyph in its original four cells");
  Check(WithWindow(target, [&](BWindow &) {
          auto *screen = panel->FindView("terminal screen");
          const float width = std::ceil(screen->StringWidth("M"));
          auto drag = [&](float from, float to) {
            screen->MouseDown(BPoint(5 + from * width, 6));
            screen->MouseUp(BPoint(5 + to * width, 6));
            return clipboard.CopySelection(*screen);
          };
          return drag(2.2f, 2.8f) == "界" && drag(2.2f, 3.8f) == "界B" &&
                 drag(3.8f, 2.2f) == "界B" && drag(2.8f, 0.2f) == "A界" &&
                 drag(0.2f, 2.8f) == "A界" && drag(0.2f, 3.8f) == "A界B";
        }), "selection includes the full glyph once from either direction");
  std::ofstream(folder / "rewrite") << "go";
  Check(Until([&] {
          return WithWindow(target, [&](BWindow &) {
            auto *screen = panel->FindView("terminal screen");
            if (!clipboard.SetText("untouched") || clipboard.CopySelection(*screen) != "untouched")
              return false;
            return clipboard.CopyCells(*screen, 0, 3) == "AXYZ";
          });
        }), "overwriting selected cells clears the old selection; only a fresh drag copies AXYZ");
  Check(target.SendMessage(B_QUIT_REQUESTED) == B_OK && Until([&] { return !target.IsValid(); }),
        "close paste test window");
}

} // namespace

int main() {
  try {
    BApplication app("application/x-vnd.Listi-TerminalDockTest");
    Fixture fixture, rightFixture;
    ClipboardFixture clipboard;
    auto *owner = new Owner();
    BMessenger main(owner);
    owner->Show();
    TerminalPanel *panel = nullptr;
    Check(WithWindow(main, [&](BWindow &) {
            owner->SetPositionAvailable(false);
            panel = owner->Start(fixture.path);
            return panel != nullptr;
          }),
          "start CLI in the file window");
    Check(WithWindow(main, [&](BWindow &) { return owner->CheckPositionTransitions(*panel); }),
          "single-panel startup and live layout switches guard dock position commands");
    Check(WithWindow(main, [&](BWindow &) { return owner->CheckOwnerLabel(0); }),
          "tab-specific CLI tracks rename, reorder, close and reopen without changing owner");
    Check(WithWindow(main, [&](BWindow &) {
            return owner->RejectStaleRestart(rightFixture.path);
          }),
          "restart confirmation captures the shell and rejects stale placement");
    Check(Enter(main, "token=live; printf ready > ready; read answer; "
                      "printf '%s:%s' \"$token\" \"$answer\" > result") &&
              Until([&] { return Read(fixture.path / "ready") == "ready"; }),
          "start an interactive command that waits for input");

    const auto removed = fixture.path / "removed before confirmation";
    Check(fs::create_directory(removed) && WithWindow(main, [&](BWindow &) {
            return owner->ConfirmRestart(removed, 0, true);
          }),
          "missing restart folder leaves the running interactive command intact");

    BRect listerFrame;
    Check(WithWindow(main, [&](BWindow &w) {
            listerFrame = w.FindView("left lister")->Bounds();
            return panel->Bounds().Width() > listerFrame.Width() * 1.5f;
          }) && Click(main, "Detach CLI") && Until([&] {
            return WithWindow(Floating(app), [&](BWindow &w) {
              return std::abs(w.Frame().Width() - listerFrame.Width()) <= 2 &&
                     std::abs(w.Frame().Height() - listerFrame.Height()) <= 2;
            });
          }), "a full-width CLI detaches at the size of its lister");
    Check(Click(Floating(app), "Dock CLI") && Until([&] {
            return PanelMatches(main, panel, 1, true);
          }), "sizing the detached window preserves the live shell");

    TerminalPanel *right = nullptr;
    Check(WithWindow(main, [&](BWindow &) {
            right = owner->Start(rightFixture.path, 1);
            return right && right != panel && !panel->IsHidden() &&
                   !right->IsHidden();
          }) &&
              Enter(main, "token=right; printf '%s' \"$token\" > ready", 1) &&
              Until([&] { return Read(rightFixture.path / "ready") == "right"; }),
          "both listers can run separate shells in their own folders");
    Check(Click(main, "Move right", nullptr, 1) && Until([&] {
            return WithWindow(main, [&](BWindow &) {
              return owner->DockIs(B_HORIZONTAL, 0);
            });
          }) &&
              Click(main, "Move above", nullptr, 1) && Until([&] {
                return WithWindow(main, [&](BWindow &) {
                  return owner->DockIs(B_VERTICAL, 1);
                });
              }) &&
              Click(main, "Move left", nullptr, 1) && Until([&] {
                return WithWindow(main, [&](BWindow &) {
                  return owner->DockIs(B_HORIZONTAL, 1) && !panel->IsHidden() &&
                         !right->IsHidden();
                });
              }),
          "shared dock moves right, above and left without hiding either CLI");

    BMessage stale;
    Check(Click(main, "Detach CLI", &stale) && Until([&] {
            return PanelMatches(Floating(app), panel, 1, true);
          }),
          "Detach CLI moves the same live view and focuses it");
    auto detached = Floating(app);
    Check(WithWindow(main, [&](BWindow &) {
            owner->RenameTab(0, "Tab 2: detached");
            return true;
          }) && Until([&] {
            return WithWindow(detached, [&](BWindow &window) {
              return std::string(window.Title()) == "Left CLI | Tab 2: detached";
            });
          }), "floating CLI title follows the owning tab's new name");
    Check(WithWindow(main, [&](BWindow &) {
            owner->RenameTab(0, "Tab 1: work");
            return true;
          }), "restore original tab label");
    Check(Click(main, "Detach CLI", nullptr, 1) && Until([&] {
            return PanelMatches(Floating(app, 1), right, 1, true, 1);
          }),
          "both CLIs can detach into independent windows");
    auto rightDetached = Floating(app, 1);
    Check(main.SendMessage(&stale) == B_OK &&
              Key(detached, "v", B_KEY_DOWN, B_COMMAND_KEY) &&
              Key(detached, "\n") && Until([&] {
                return Read(fixture.path / "result") == "live:continuéd";
              }),
          "stale placement is ignored; detached clipboard completes the command");
    Check(Click(rightDetached, "Dock CLI", nullptr, 1) && Until([&] {
            return !rightDetached.IsValid() &&
                   PanelMatches(main, right, 1, true, 1);
          }),
          "right CLI docks without disturbing the detached left CLI");
    Check(Click(detached, "Dock CLI") && Until([&] {
            return !detached.IsValid() && PanelMatches(main, panel, 1, true);
          }),
          "Dock CLI returns focus to the same terminal and closes its window");
    Check(Enter(main, "printf '%s' \"$token\" > after") && Until([&] {
            return Read(fixture.path / "after") == "live";
          }),
          "shell variables and working directory survive both moves");

    Check(Click(main, "Detach CLI") && Until([&] {
            return PanelMatches(Floating(app), panel, 1, true);
          }),
          "can detach again");
    detached = Floating(app);
    Check(detached.SendMessage(B_QUIT_REQUESTED) == B_OK && Until([&] {
            return !detached.IsValid() && PanelMatches(main, panel, 1, true);
          }),
          "window close docks instead of stopping the shell");

    Check(Click(main, "Detach CLI") && Until([&] {
            return PanelMatches(Floating(app), panel, 1, true);
          }),
          "can detach after closing the floating window");
    detached = Floating(app);
    auto columnsOf = [](BView &screen) {
      return int((screen.Bounds().Width() - 10) / std::ceil(screen.StringWidth("M")));
    };
    int originalColumns = 0;
    float originalWidth = 0;
    Check(WithWindow(detached, [&](BWindow &window) {
            auto *screen = panel->FindView("terminal screen");
            if (!screen)
              return false;
            originalColumns = columnsOf(*screen);
            originalWidth = window.Bounds().Width();
            window.ResizeBy(96, 0);
            return true;
          }) && Until([&] {
            return WithWindow(detached, [&](BWindow &) {
              auto *screen = panel->FindView("terminal screen");
              return screen && columnsOf(*screen) > originalColumns;
            });
          }), "enlarge floating CLI before creating scrollback");
    int captureColumns = 0;
    auto copiedLinesMatch = [&](bool history, int resize = 0) {
      return WithWindow(detached, [&](BWindow &) {
        auto *screen = panel->FindView("terminal screen");
        if (!screen)
          return false;
        const int columns = columnsOf(*screen);
        if (!history)
          captureColumns = columns;
        if ((resize < 0 && columns >= captureColumns) ||
            (resize > 0 && columns <= captureColumns))
          return false;
        if (history) {
          BMessage key(B_KEY_DOWN);
          const char bytes[] = {B_PAGE_UP, 0};
          key.AddString("bytes", bytes);
          key.AddInt32("modifiers", B_SHIFT_KEY);
          for (int i = 0; i < 4; ++i)
            panel->HandleKey(&key);
        }
        return clipboard.CopyCells(*screen, 2, 0) == std::string(captureColumns + 1, 'x') + "  \nY";
      });
    };
    Check(Enter(detached, "set -- $(stty size); printf '\\033[3J\\033[2J\\033[H'; "
                          "printf '%*s' $((1+$2)) '' | tr ' ' x; printf '  \\nY\\n'") &&
          Until([&] { return copiedLinesMatch(false); }),
          "clipboard joins a wrapped line but preserves literal spaces and a real newline");
    Check(Enter(detached, "set -- $(stty size); for ((i=0;i<2*$1;i++)); do echo Z; done; touch scrolled") &&
          Until([&] {
            // The shell can touch its marker before Listi drains the PTY.
            // Seeing a filler row in the live viewport proves the wrapped
            // sample has actually been pushed into scrollback before resize.
            return fs::exists(fixture.path / "scrolled") &&
                   WithWindow(detached, [&](BWindow &) {
                     auto *screen = panel->FindView("terminal screen");
                     return screen && clipboard.CopyCells(*screen, 1, 0) == "Z\nZ";
                   });
          }) && Until([&] { return copiedLinesMatch(true); }),
          "clipboard preserves the same logical lines in scrollback");
    auto resizeAndCopy = [&](float width, int direction) {
      return WithWindow(detached, [&](BWindow &window) {
               window.ResizeTo(width, window.Bounds().Height());
               return true;
             }) && Until([&] { return copiedLinesMatch(true, direction); });
    };
    Check(resizeAndCopy(originalWidth, -1),
          "narrower CLI copies the hidden tail of a crossed scrollback row");
    Check(resizeAndCopy(originalWidth + 192, 1),
          "wider CLI copies no padding between wrapped scrollback rows");
    Check(Enter(detached, "set -- $(stty size); for ((i=0;i<2*$1;i++)); do "
                          "printf '%03d\\n' \"$i\"; done; exit") &&
              Until([&] { return PanelMatches(detached, panel, 1, false); }),
          "rebound polling notices PTY exit while detached");
    Check(WithWindow(detached, [&](BWindow &) {
            auto *screen = panel->FindView("terminal screen");
            if (!screen)
              return false;
            const auto first = clipboard.CopyCells(*screen);
            auto page = [&](char code) {
              BMessage key(B_KEY_DOWN);
              const char bytes[] = {code, 0};
              key.AddString("bytes", bytes);
              key.AddInt32("modifiers", B_SHIFT_KEY);
              panel->HandleKey(&key);
              return clipboard.CopyCells(*screen);
            };
            const auto previous = page(B_PAGE_UP);
            return previous.size() == 3 &&
                   previous.find_first_not_of("0123456789") == std::string::npos &&
                   previous != first && page(B_PAGE_DOWN) == first;
          }),
          "Shift+Page Up reads older output after exit; Shift+Page Down returns");
    Check(Click(detached, "Close CLI") &&
              Until([&] { return !detached.IsValid(); }) &&
              Enter(main, "printf '%s' \"$token\" > after", 1) &&
              Until([&] { return Read(rightFixture.path / "after") == "right"; }),
          "closing the floating left CLI leaves the right shell running");
    Check(WithWindow(main, [&](BWindow &) {
            return owner->ConfirmRestart(fixture.path, 1, false);
          }) && Enter(main, "printf '%s' \"${token:-fresh}\" > restarted", 1) &&
              Until([&] { return Read(fixture.path / "restarted") == "fresh"; }),
          "successful restart opens a new shell in the confirmed folder");
    Check(WithWindow(main, [&](BWindow &) {
            return owner->StartFloating(fixture.path);
          }) && Until([&] {
                return PanelMatches(Floating(app), panel, 2, true);
              }),
          "direct button starts a closed CLI already detached in a single dispatch");
    detached = Floating(app);
    Check(Click(main, "Detach CLI", nullptr, 1) && Until([&] {
            return PanelMatches(Floating(app, 1), right, 2, true, 1);
          }), "detach the right CLI before transferring its lister");
    auto moving = Floating(app, 1);
    auto *destination = new Owner();
    BMessenger next(destination);
    destination->Show();
    Check(WithWindow(main, [&](BWindow &) {
            return WithWindow(next, [&](BWindow &) {
              return owner->TransferRightCLI(*destination);
            });
          }), "transfer the floating right CLI once to a new owner");
    Check(main.SendMessage(B_QUIT_REQUESTED) == B_OK &&
              Until([&] { return !main.IsValid() && !detached.IsValid(); }),
          "quitting the owner also closes its floating CLI");
    Check(moving.IsValid() && Click(moving, "Dock CLI") && Until([&] {
            return !moving.IsValid() && PanelMatches(next, right, 2, true);
          }), "the transferred floating CLI docks into the new owner's left slot");
    Check(WithWindow(next, [&](BWindow &) {
            return destination->MoveWithinWindow(0, 1, right, 101) &&
                   destination->MoveWithinWindow(1, 0, right, 101);
          }), "same-window moves to either lister preserve the CLI and its originating tab");
    Check(next.SendMessage(B_QUIT_REQUESTED) == B_OK &&
              Until([&] { return !next.IsValid(); }), "close the new CLI owner");
    CheckPasteLimit(app, fixture.path, clipboard);
  } catch (const std::exception &e) {
    std::cerr << "FAIL " << e.what() << '\n';
    return 1;
  }
  return 0;
}
