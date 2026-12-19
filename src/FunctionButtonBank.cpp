// SPDX-License-Identifier: MIT
#include "ShortcutHintInput.h"
#include "FunctionButtonBank.h"
#include "FolderPlayer.h"

#include "MainWindowMenu.h"
#include "WorkspaceActions.h"
#include <Button.h>
#include <GridLayout.h>
#include <GridView.h>
#include <GroupLayout.h>
#include "VirtualFile.h"
#include <utility>
#include <Catalog.h>

#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "FunctionButtonBank"


namespace Listi {

FunctionButtonBank::FunctionButtonBank(MainWindowMenu &menu)
    : BGroupView(B_VERTICAL, 5), fMenu(menu) {
  SetName("workspace action buttons");
  fPlay = new ShortcutButton("selection play", B_TRANSLATE("Play"), new BMessage(kFolderPlay));
  fPlay->SetToolTip(B_TRANSLATE("Play from the selected file (Command+J)"));
  GroupLayout()->AddView(fPlay);
  fPlay->Hide();
  SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));
}

void FunctionButtonBank::SetActions(const std::vector<int32> &actions,
                                    bool compact, bool wrap) {
  if (fGrid && fCompact == compact && fWrap == wrap && fActions == actions)
    return;
  fCompact = compact;
  fWrap = wrap;
  fActions = actions;
  fMenu.ClearFunctionActions();
  if (fGrid) {
    GroupLayout()->RemoveView(fGrid);
    delete fGrid;
  }

  const int columns = wrap ? 3 : (compact ? 5 : 6);
  fGrid = new BGridView(compact ? 3 : 5, 5);
  int index = 0;
  for (auto id : fActions) {
    if (id < 0 || id >= WorkspaceLayout::ActionButtonCount)
      continue;
    const auto &action = kWorkspaceActions[id];
    fMenu.AddFunctionAction(action);
    BString label(ActionText(action.label));
    if (!compact && action.message != kNone && *action.shortcut)
      label << " [" << action.shortcut << "]";
    auto button = new ShortcutButton(label, new BMessage(action.message));
    BString hint(B_TRANSLATE(
        "Command+%shortcut% (normally Alt). File shortcuts apply outside text fields."));
    hint.ReplaceFirst("%shortcut%", action.shortcut);
    button->SetToolTip(*action.shortcut ? hint.String() : ActionText(action.description));
    button->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));
    fGrid->GridLayout()->AddView(button, index % columns, index / columns);
    ++index;
  }
  GroupLayout()->AddView(int32(0), fGrid);
  LabelTransfers();
}

void FunctionButtonBank::SetPlayback(bool visible, bool enabled) {
  fPlay->SetEnabled(enabled);
  if (visible == fPlay->IsHidden(fPlay)) {
    if (visible) fPlay->Show(); else fPlay->Hide();
  }
}

void FunctionButtonBank::SetDestination(std::string arrow, std::string folder) {
  if (arrow != fArrow || folder != fFolder) {
    fArrow = std::move(arrow);
    fFolder = std::move(folder);
    LabelTransfers();
  }
}

void FunctionButtonBank::LabelTransfers() {
  if (!fGrid)
    return;
  for (int32 i = 0; i < fGrid->CountChildren(); ++i) {
    auto *button = dynamic_cast<BButton *>(fGrid->ChildAt(i));
    const auto what = button->Message()->what;
    if (what != kCopy && what != kMove)
      continue;
    BString label(what == kCopy ? B_TRANSLATE("Copy") : B_TRANSLATE("Move"));
    BString hint(label);
    if (!fArrow.empty()) {
      BString leaf(LocationLeaf(fFolder).c_str());
      if (leaf.IsEmpty()) leaf = fFolder.empty() ? "?" : "/";
      if (leaf.CountChars() > 12) {
        leaf.TruncateChars(11);
        leaf << "…";
      }
      label << ' ' << fArrow.c_str() << ' ' << leaf;
      BString sentence(B_TRANSLATE("%action% to %folder%"));
      sentence.ReplaceFirst("%action%", hint);
      sentence.ReplaceFirst("%folder%", fFolder.empty()
          ? B_TRANSLATE("other panel (no folder)") : fFolder.c_str());
      hint = sentence;
    }
    const char *shortcut = what == kCopy ? "Shift+C" : "M";
    if (!fCompact && fArrow.empty())
      label << " [" << shortcut << "]";
    BString keys(B_TRANSLATE("Command+%shortcut% (normally Alt)"));
    keys.ReplaceFirst("%shortcut%", shortcut);
    hint << "\n" << keys;
    button->SetLabel(label);
    button->SetToolTip(hint.String());
  }
}

}
