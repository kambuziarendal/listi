// SPDX-License-Identifier: MIT
#include "WindowKeyFilter.h"
#include "FolderTabs.h"
#include "Common.h"
#include "InspectorEditor.h"
#include "Pane.h"
#include "TerminalPanel.h"
#include "VirtualFile.h"
#include <Clipboard.h>
#include <MenuBar.h>
#include <MenuItem.h>
#include <TextView.h>
#include <Window.h>
#include <cstring>
#include <utility>

namespace {
struct TabBinding { char key; uint32 command; };
constexpr TabBinding tabBindings[] = {{'T', Listi::kTabNew}, {'W', Listi::kTabClose},
                                     {'[', Listi::kTabPrevious}, {']', Listi::kTabNext}};
constexpr uint32 commanderActions[] = {kCopy, kMove, kMkdir, kDelete};

Pane *OwningPane(BView *view) {
  for (; view; view = view->Parent())
    if (auto pane = dynamic_cast<Pane *>(view))
      return pane;
  return nullptr;
}
bool InFlatResults(const BView *view) {
  for (; view; view = view->Parent())
    if (view->Name() && !strcmp(view->Name(), "flat results"))
      return true;
  return false;
}
} // namespace

namespace Listi {
char WindowKeyFilter::TabShortcut(uint32 action, BView *focus) {
  if (!OwningPane(focus) || dynamic_cast<BTextView *>(focus)) return 0;
  for (auto binding : tabBindings)
    if (binding.command == action) return binding.key;
  return 0;
}

int WindowKeyFilter::CommanderFunctionKey(uint32 action, BView *focus) {
  auto *pane = OwningPane(focus);
  if (!(pane ? pane->FileListContains(focus) : InFlatResults(focus)))
    return 0;
  for (int i = 0; i < 4; ++i)
    if (commanderActions[i] == action) return 5 + i;
  return 0;
}

const char *WindowKeyFilter::DeleteShortcut(uint32 action) {
  if (action == kDelete) return "Delete";
  if (action == kPermanentDelete) return "Shift+Delete";
  return nullptr;
}

bool WindowKeyFilter::CanUseDeleteShortcut(uint32 action, BView *focus) {
  auto *pane = OwningPane(focus);
  // Only the current Miller column is navigable. Its preview and ancestors
  // must not apply a key to the selection of a different column.
  return pane && pane->FileListContains(focus) && (focus->Flags() & B_NAVIGABLE) &&
         !focus->IsHidden() && !dynamic_cast<BTextView *>(focus) &&
         pane->SelectionRevision() >= 0 && pane->LastSelectionSummary().selected > 0 &&
         (pane->Path()[0] == '/' || pane->IsSearchList() ||
          (action == kPermanentDelete && IsPermanentDeleteNetworkFolder(pane->Path())));
}

WindowKeyFilter::WindowKeyFilter(const bool &commanderKeys, FileKeyAction fileKeyAction)
    : BMessageFilter(B_KEY_DOWN), commanderKeys(commanderKeys),
      fileKeyAction(std::move(fileKeyAction)) {}

filter_result WindowKeyFilter::Filter(BMessage *m, BHandler **target) {
  const char *bytes = m->GetString("bytes", "");
  auto window = dynamic_cast<BWindow *>(Looper());
  auto *focus = window ? window->CurrentFocus() : nullptr;
  if (HandleInspectorEditorKey(focus, *m))
    return B_SKIP_MESSAGE;
  const int32 modifiers = m->GetInt32("modifiers", 0);
  const int32 raw = m->GetInt32("raw_char", bytes[0]);
  const bool historyKey = (raw == 'z' || raw == 'Z') &&
      (modifiers & (B_COMMAND_KEY | B_OPTION_KEY | B_CONTROL_KEY)) == B_COMMAND_KEY;
  for (auto *view = focus; view; view = view->Parent()) {
    if (auto panel = dynamic_cast<Listi::TerminalPanel *>(view)) {
      if (panel->HasFocus())
        return (panel->HandleKey(m) || historyKey) ? B_SKIP_MESSAGE : B_DISPATCH_MESSAGE;
      break;
    }
  }
  auto *text = dynamic_cast<BTextView *>(focus);
  if (historyKey) {
    const bool redo = modifiers & B_SHIFT_KEY;
    if (text) {
      bool isRedo = false;
      if (text->UndoState(&isRedo) != B_UNDO_UNAVAILABLE && isRedo == redo)
        text->Undo(be_clipboard);
    } else if (OwningPane(focus) && !m->GetInt32("be:key_repeat", 0)) {
      Looper()->PostMessage(redo ? kRedoFileAction : kUndoFileAction);
    }
    return B_SKIP_MESSAGE;
  }
  // Window menu accelerators otherwise claim Command+A/C/V before the text
  // control can select/copy/paste. Route editing commands to the focused
  // view, not to the file panel. Explicit menu and button clicks still act on
  // files.
  if (bytes[0] == B_ESCAPE) {
    const char *name =
        text && text->Parent() ? text->Parent()->Name() : nullptr;
    if (name && !strcmp(name, "filter")) {
      if (auto parent = OwningPane(text->Parent())) {
        Looper()->PostMessage(kClearFilter, parent);
        return B_SKIP_MESSAGE;
      }
    }
    Looper()->PostMessage(kInlineCancel);
    return B_SKIP_MESSAGE;
  }
  if (text) {
    if (m->GetInt32("modifiers", 0) & B_COMMAND_KEY) {
      int32 key = m->GetInt32("raw_char", bytes[0]);
      uint32 edit = 0;
      switch (key) {
      case 'a':
      case 'A':
        edit = B_SELECT_ALL;
        break;
      case 'c':
      case 'C':
        edit = B_COPY;
        break;
      case 'v':
      case 'V':
        edit = B_PASTE;
        break;
      case 'x':
      case 'X':
        edit = B_CUT;
        break;
      }
      if (edit) {
        Looper()->PostMessage(edit, text);
        return B_SKIP_MESSAGE;
      }
      // A custom Rename accelerator belongs to the file panel, not to the
      // path/filter field. Consult the actual menu binding, not a second list.
      constexpr uint32 chordMask = B_COMMAND_KEY | B_SHIFT_KEY | B_OPTION_KEY | B_CONTROL_KEY;
      if ((modifiers & chordMask) == (B_COMMAND_KEY | B_SHIFT_KEY)) {
        auto *bar = window->KeyMenuBar();
        auto *rename = bar ? bar->FindItem(uint32(kRename)) : nullptr;
        uint32 bound = 0;
        const int32 upper = key >= 'a' && key <= 'z' ? key - 'a' + 'A' : key;
        if (rename && rename->Shortcut(&bound) == upper && (bound & B_SHIFT_KEY))
          return B_SKIP_MESSAGE;
      }
      // Do not invoke file actions while editing a path, filter or command.
      // Command+F remains available to enter the active pane's name filter.
      if (key != 0 && strchr("eEmMrRnNdDiIsSlLtToO", key))
        return B_SKIP_MESSAGE;
      if ((key == 'y' || key == 'Y' || key == 'b' || key == 'B') &&
          (m->GetInt32("modifiers", 0) & B_SHIFT_KEY))
        return B_SKIP_MESSAGE;
    }
  }
  // Browsing-only shortcuts: text fields and inline questions retain their
  // own editing keys. Resolve the actual focused pane, not a queued role.
  if (bytes[0] == B_DELETE && bytes[1] == '\0') {
    constexpr uint32 shift = B_SHIFT_KEY | B_LEFT_SHIFT_KEY | B_RIGHT_SHIFT_KEY;
    constexpr uint32 locks = B_CAPS_LOCK | B_NUM_LOCK | B_SCROLL_LOCK;
    const uint32 action = (modifiers & shift) ? kPermanentDelete : kDelete;
    if (*target != focus || (modifiers & ~(shift | locks)) ||
        !CanUseDeleteShortcut(action, focus))
      return B_DISPATCH_MESSAGE;
    if (!m->GetInt32("be:key_repeat", 0))
      fileKeyAction(action, focus);
    return B_SKIP_MESSAGE;
  }
  if (bytes[0] == B_FUNCTION_KEY) {
    const int32 key = m->GetInt32("key", 0);
    if (text || (modifiers & (B_COMMAND_KEY | B_CONTROL_KEY | B_OPTION_KEY |
                              B_SHIFT_KEY | B_MENU_KEY)) ||
        key < B_F5_KEY || key > B_F8_KEY)
      return B_DISPATCH_MESSAGE;
    const uint32 action = commanderActions[key - B_F5_KEY];
    if (commanderKeys && CommanderFunctionKey(action, focus) && m->GetInt32("be:key_repeat", 0) == 0 &&
        fileKeyAction(action, focus))
      return B_SKIP_MESSAGE;
    return B_DISPATCH_MESSAGE;
  }
  if (!text && window && OwningPane(window->CurrentFocus()) &&
      (modifiers & (B_COMMAND_KEY | B_CONTROL_KEY | B_OPTION_KEY | B_SHIFT_KEY)) ==
          (B_COMMAND_KEY | B_OPTION_KEY)) {
    const int32 key = raw >= 'a' && raw <= 'z' ? raw - 'a' + 'A' : raw;
    for (auto binding : tabBindings) {
      if (key == binding.key) {
        Looper()->PostMessage(binding.command);
        return B_SKIP_MESSAGE;
      }
    }
  }
  if (!text &&
      (modifiers & (B_COMMAND_KEY | B_CONTROL_KEY | B_OPTION_KEY |
                    B_SHIFT_KEY)) == B_COMMAND_KEY &&
      (raw == '[' || raw == ']')) {
    auto pane = OwningPane(window ? window->CurrentFocus() : nullptr);
    if (pane) {
      Looper()->PostMessage(raw == '[' ? kBack : kForward, pane);
      return B_SKIP_MESSAGE;
    }
  }
  if (!text && (modifiers & B_COMMAND_KEY) && !(modifiers & B_SHIFT_KEY) &&
      strchr("cCxXvV", raw) && raw != 0) {
    auto pane = OwningPane(window ? window->CurrentFocus() : nullptr);
    if (!pane && !InFlatResults(focus))
      return B_SKIP_MESSAGE;
  }
  if (bytes[0] == B_TAB) {
    auto view = dynamic_cast<BView *>(*target);
    while (view) {
      if (view->Name() && !strcmp(view->Name(), "files")) {
        Looper()->PostMessage(kSwitch);
        return B_SKIP_MESSAGE;
      }
      view = view->Parent();
    }
  }
  return B_DISPATCH_MESSAGE;
}
} // namespace Listi
