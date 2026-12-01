// SPDX-License-Identifier: MIT
#include "WorkspaceToolbar.h"

#include "Common.h"
#include "OpenWith.h"
#include <Button.h>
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
  fBank->SetDestination(available ? arrow : "", available && destination ? destination : "");
  SetViewVisible(fTransferTarget, available);
  SetBankVisible(!fBank->IsHidden(fBank));
  fMenu.SetTransferDirection(available ? direction : nullptr, estimate);
}

void WorkspaceToolbar::SyncSelectionAction() {
  auto *files = fMenu.SubmenuAt(0);
  if (auto *old = files->FindItem(kSendSelection)) {
    files->RemoveItem(old);
    delete old;
  }
  const auto &action = fPrefs.selectionAction;
  if (action.HasInt64("id")) {
    auto command = BMessage(kSendSelection);
    command.AddMessage("configured", &action);
    auto label = action.GetString("label", "");
    fSelection->SetLabel(label);
    fSelection->SetMessage(new BMessage(command));
    files->AddItem(new BMenuItem(label, new BMessage(command)));
  }
  SetViewVisible(fSelection, action.HasInt64("id"));
  SetBankVisible(!fBank->IsHidden(fBank));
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
                         (zone == fBottom && !fSelection->IsHidden(fSelection)));
  }
}

void WorkspaceToolbar::Refresh(bool promptPending) {
  const bool available = !fPrefs.SinglePane() && !Actions().empty();
  const bool requested = fPrefs.ActionButtonsVisible();
  const bool visible = available && requested && !promptPending;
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
  if (fPrefs.SinglePane() || Actions().empty())
    return false;
  auto &choice =
      fPrefs.IsSmidja() ? fPrefs.smidjaButtons : fPrefs.tviskiptButtons;
  choice = !fPrefs.ActionButtonsVisible();
  Refresh(promptPending);
  return true;
}

} // namespace Listi
