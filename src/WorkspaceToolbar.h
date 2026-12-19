// SPDX-License-Identifier: MIT
#pragma once
#include <SupportDefs.h>
#include <string>
#include <utility>
#include <vector>

class BButton;
class BGroupView;
class BTextControl;
class BWindow;
class MainWindowMenu;
struct Preferences;

namespace Listi {

class FunctionButtonBank;

// The window layout owns both tool zones and their controls after attachment.
class WorkspaceToolbar {
public:
  WorkspaceToolbar(BWindow &window, MainWindowMenu &menu, Preferences &prefs);

  ~WorkspaceToolbar();
  BGroupView *Left() const {return zones[3];}
  BGroupView *Right() const {return zones[4];}
  BGroupView *Middle() const {return zones[2];}
  bool HasMiddle() const;
  BGroupView *Top() const { return fTop; }
  BGroupView *Bottom() const { return fBottom; }
  const char *CommandText() const;

  void SetPlayback(bool visible, bool enabled);
  void SetTransferTarget(int source, bool available, const char *destination, const char *estimate = "");
  void Arrange();
  void SyncSelectionAction();
  void ApplyVisibility(bool promptPending);
  void Resize(float width, bool promptPending);
  void Refresh(bool promptPending);
  bool Toggle(bool promptPending);

private:
  const std::vector<int32> &Actions() const;
  void BuildNamedBars();
  // Buttons with their shown label, which the destination arrow is added to.
  std::vector<std::pair<BButton*,std::string>> transfers;
  std::string arrow, destination;
  bool narrowBars=false;
  BGroupView *zones[5];
  void ChooseDensity(float width);
  void SetBankVisible(bool visible);

  BWindow &fWindow;
  MainWindowMenu &fMenu;
  Preferences &fPrefs;
  BGroupView *fTop, *fBottom;
  FunctionButtonBank *fBank;
  BTextControl *fCommand;
  BButton *fSelection;
};

} // namespace Listi
