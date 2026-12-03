// SPDX-License-Identifier: MIT
#include "ShortcutHintInput.h"
#include "WorkspaceToolbar.h"

#include "Common.h"
#include "OpenWith.h"
#include "SelectionLibrary.h"
#include <GridView.h>
#include <GridLayout.h>
#include "VirtualFile.h"
#include <Button.h>
#include <algorithm>
#include <MenuItem.h>
#include "ExplicitSubmit.h"
#include "FunctionButtonBank.h"
#include "MainWindowMenu.h"
#include "ViewVisibility.h"
#include "WorkspaceActions.h"
#include <GroupLayout.h>
#include <GroupView.h>
#include <StringView.h>
#include <TextControl.h>
#include <TextView.h>
#include <Window.h>

namespace Listi {

WorkspaceToolbar::WorkspaceToolbar(BWindow &window, MainWindowMenu &menu,
                                   Preferences &prefs)
    : fWindow(window), fMenu(menu), fPrefs(prefs),
      fTop(new BGroupView(B_VERTICAL, 5)),
      fBottom(new BGroupView(B_VERTICAL, 5)),
      fBank(new FunctionButtonBank(menu)),
      fCommand(new BTextControl("Command:", "", nullptr)),
      fTransferTarget(new BStringView("panel transfer target", "")) {
  fTop->SetName("top workspace tools");
  fTop->GroupLayout()->SetInsets(8, 4, 8, 4);
  fBottom->SetName("bottom workspace tools");
  fBottom->GroupLayout()->SetInsets(8, 4, 8, 8);
  fCommand->TextView()->AddFilter(
      new ExplicitSubmit(BMessenger(&window), BMessage(kCommand)));
  fCommand->SetToolTip(
      "Runs a shell command in the active directory using Terminal.");
  fTransferTarget->SetTruncation(B_TRUNCATE_MIDDLE);
  fTransferTarget->SetExplicitMinSize(BSize(0, B_SIZE_UNSET));
  fTransferTarget->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));
  fTransferTarget->Hide();
  fTop->AddChild(fTransferTarget);
  fBottom->AddChild(fBank);
  fBottom->AddChild(fCommand);
  fSelection = new BButton("user selection action", "", nullptr);
  fBottom->AddChild(fSelection);
  fSelection->Hide();
  for(auto &zone:zones) {zone=new BGroupView(B_VERTICAL,2); zone->Hide();}
  fTop->AddChild(zones[0]);
  fBottom->AddChild(zones[1]);
}

const char *WorkspaceToolbar::CommandText() const { return fCommand->Text(); }

void WorkspaceToolbar::SetTransferTarget(int source, bool available, const char *destination,
                                          const char *estimate) {
  const char *direction =
      fPrefs.panelsStacked ? (source == 0 ? "Top → Bottom" : "Bottom → Top")
                           : (source == 0 ? "Left → Right" : "Right → Left");
  BString label;
  if (available) {
    label << "Copy / Move: " << direction << "   "
          << (destination ? destination : "Open a destination folder");
  }
  if (*estimate) label << "   " << estimate;
  if (label != fTransferTarget->Text()) {
    fTransferTarget->SetText(label);
    fTransferTarget->SetToolTip(label.IsEmpty() ? nullptr : label.String());
  }
  const char *arrow = fPrefs.panelsStacked ? (source == 0 ? "↓" : "↑")
                                          : (source == 0 ? "→" : "←");
  this->arrow = available ? arrow : "";
  this->destination = available && destination ? destination : "";
  for (auto &entry : transfers) {
    const auto base = entry.first->Name();
    auto label = std::string(base) + (available ? std::string(" ") + arrow : "");
    entry.first->SetLabel(label.c_str());
    entry.first->SetToolTip(available ? destination : "No opposite file panel");
    entry.first->SetEnabled(available);
  }
  fBank->SetDestination(available ? arrow : "", available && destination ? destination : "");
  SetViewVisible(fTransferTarget, available);
  SetBankVisible(!fBank->IsHidden(fBank));
  fMenu.SetTransferDirection(available ? direction : nullptr, estimate);
}

void WorkspaceToolbar::SyncSelectionAction() {
  auto *files = fMenu.SubmenuAt(0);
  while (auto *old = files->FindItem(kSendSelection)) {
    files->RemoveItem(old);
    delete old;
  }
  const auto actions = SelectionLibrary(fPrefs.selectionAction);
  for (const auto &action : actions) {
    BMessage command(kSendSelection);
    command.AddMessage("configured", &action);
    auto label = action.GetString("label", "");
    files->AddItem(new BMenuItem(label, new BMessage(command)));
    if (&action == &actions.front()) {
      fSelection->SetLabel(label);
      fSelection->SetMessage(new BMessage(command));
    }
  }
  SetViewVisible(fSelection, !actions.empty() && !fPrefs.toolbars.customized);
  BuildNamedBars();
  SetBankVisible(!fBank->IsHidden(fBank));
}

WorkspaceToolbar::~WorkspaceToolbar() {
  if (!Middle()->Parent()) delete Middle();
}

bool WorkspaceToolbar::HasMiddle() const {
  for (const auto &bar:fPrefs.toolbars.bars)
    if (bar.shown && !bar.items.empty() && bar.dock==ToolbarDock::Between) return true;
  return false;
}

void WorkspaceToolbar::BuildNamedBars() {
  transfers.clear();
  for (auto zone:zones) {
    while (auto child=zone->ChildAt(0)) { child->RemoveSelf(); delete child; }
  }
  narrowBars=fWindow.Bounds().Width()<850;
  const auto library=SelectionLibrary(fPrefs.selectionAction);
  for (const auto &bar:fPrefs.toolbars.bars) {
    if (!bar.shown) continue;
    const auto dock=(bar.dock==ToolbarDock::Between && fPrefs.SinglePane())?ToolbarDock::Bottom:bar.dock;
    const bool column=dock==ToolbarDock::Left || dock==ToolbarDock::Right ||
                       (dock==ToolbarDock::Between && !fPrefs.panelsStacked);
    auto grid=new BGridView(2,2);
    grid->SetName(bar.name.c_str());
    int index=0;
    for (const auto &item:bar.items) {
      BMessage command;
      std::string label=item.label;
      if (item.command>=0 && item.command<WorkspaceLayout::ActionButtonCount) {
        const auto &builtIn=kWorkspaceActions[item.command];
        command.what=builtIn.message;
        if(label.empty()) label=builtIn.label;
      } else {
        auto found=std::find_if(library.begin(),library.end(),[&](const auto &action){
          return action.GetInt64("id",0)==item.command;
        });
        if(found==library.end()) continue;
        command.what=kSendSelection;
        command.AddMessage("configured",&*found);
        if(label.empty()) label=found->GetString("label","");
      }
      auto button=new ShortcutButton(label.c_str(),label.c_str(),new BMessage(command));
      if(command.what==kCopy || command.what==kMove) {
        transfers.emplace_back(button,command.what);
        button->SetEnabled(!arrow.empty());
        if(!arrow.empty()) button->SetLabel((label+" "+arrow).c_str());
        button->SetToolTip(destination.c_str());
      }
      int columns=column?1:(narrowBars?2:6);
      grid->GridLayout()->AddView(button,index%columns,index/columns);
      ++index;
    }
    if(index) zones[int(dock)]->AddChild(grid); else delete grid;
  }
  for(auto zone:zones) SetViewVisible(zone,zone->CountChildren()>0);
}

void WorkspaceToolbar::Arrange() {
  SyncSelectionAction();
  auto *bankZone = fPrefs.bankTop ? fTop : fBottom;
  if (fBank->Parent() != bankZone) {
    (fPrefs.bankTop ? fBottom : fTop)->GroupLayout()->RemoveView(fBank);
    bankZone->GroupLayout()->AddView(int32(0), fBank);
  }
  auto *commandZone = fPrefs.commandTop ? fTop : fBottom;
  if (fCommand->Parent() != commandZone) {
    (fPrefs.commandTop ? fBottom : fTop)->GroupLayout()->RemoveView(fCommand);
    commandZone->AddChild(fCommand);
  }
  ChooseDensity(fWindow.Bounds().Width());
}

void WorkspaceToolbar::ApplyVisibility(bool promptPending) {
  SetViewVisible(fCommand, fPrefs.command && !fPrefs.SinglePane());
  Refresh(promptPending);
}

void WorkspaceToolbar::Resize(float width, bool promptPending) {
  if(fPrefs.toolbars.customized && narrowBars!=(width<850)) BuildNamedBars();
  ChooseDensity(width);
  Refresh(promptPending);
}

const std::vector<int32> &WorkspaceToolbar::Actions() const {
  return fPrefs.fullActionButtons ? fPrefs.actionButtons : kCompactWorkspaceActions;
}

void WorkspaceToolbar::ChooseDensity(float width) {
  const bool narrow = fPrefs.fullActionButtons && fPrefs.adaptive && width < 850;
  fBank->SetActions(Actions(), !fPrefs.fullActionButtons || narrow, narrow);
}

void WorkspaceToolbar::SetBankVisible(bool visible) {
  SetViewVisible(fBank, visible);
  for (auto *zone : {fTop, fBottom}) {
    const bool hasBank = fBank->Parent() == zone && !fBank->IsHidden(fBank);
    const bool hasCommand =
        fCommand->Parent() == zone && !fCommand->IsHidden(fCommand);
    const bool hasTransfer =
        fTransferTarget->Parent() == zone && !fTransferTarget->IsHidden(fTransferTarget);
    SetViewVisible(zone, hasBank || hasCommand || hasTransfer ||
                         (zone == fBottom && (!fSelection->IsHidden(fSelection) || !zones[1]->IsHidden(zones[1]))) ||
                         (zone == fTop && !zones[0]->IsHidden(zones[0])));
  }
}

void WorkspaceToolbar::Refresh(bool promptPending) {
  const bool available = fPrefs.toolbars.customized ? !fPrefs.toolbars.bars.empty() : !fPrefs.SinglePane() && !Actions().empty();
  const bool requested = fPrefs.ActionButtonsVisible();
  for(auto zone:zones) SetViewVisible(zone,zone->CountChildren()>0 && !promptPending && requested);
  const bool visible = available && requested && !promptPending && !fPrefs.toolbars.customized;
  bool overflow = false;
  SetBankVisible(visible);
  if (visible) {
    // Showing a layout item invalidates layout but does not run it inline.
    // Measure before the window's auto-size pass can impose a larger frame.
    auto minimum = fWindow.GetLayout()->MinSize();
    const auto bounds = fWindow.Bounds();
    if (minimum.width > bounds.Width()) {
      fBank->SetActions(Actions(), true, true);
      minimum = fWindow.GetLayout()->MinSize();
    }
    overflow =
        minimum.width > bounds.Width() || minimum.height > bounds.Height();
    if (overflow)
      SetBankVisible(false);
  }
  fMenu.SetFunctionButtonState(available, requested, overflow,
                             fPrefs.CanToggleFullActionButtons(),
                             fPrefs.fullActionButtons);
}

bool WorkspaceToolbar::Toggle(bool promptPending) {
  if (fPrefs.SinglePane() && fPrefs.toolbars.customized) {
    fPrefs.buttons = !fPrefs.buttons;
    Refresh(promptPending);
    return true;
  }
  if (fPrefs.SinglePane() || (!fPrefs.toolbars.customized && Actions().empty()))
    return false;
  auto &choice =
      fPrefs.IsSmidja() ? fPrefs.smidjaButtons : fPrefs.tviskiptButtons;
  choice = !fPrefs.ActionButtonsVisible();
  Refresh(promptPending);
  return true;
}

} // namespace Listi
