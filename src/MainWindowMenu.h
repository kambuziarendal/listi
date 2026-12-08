// SPDX-License-Identifier: MIT
#pragma once
#include <MenuBar.h>
#include <map>
#include <string>
#include <vector>

constexpr uint32 kMoveTabToWindow = 'mtow';

class BMessenger;
namespace Listi {
class SavedSearches;

struct MenuCommand {
  const char *menu;
  const char *group;
  const char *label;
  uint32 command;
  bool defaultDirect;
  char shortcut = 0;
  uint32 modifiers = 0;
};

// Entries are ordered by menu and then by group, in presentation order.
const std::vector<MenuCommand> &MenuCommands();
}
struct WorkspaceAction;
struct WorkspaceLayout;

constexpr uint32 kResumeArchiveEdits = 'ared', kEditExternally = 'edex',
                 kNetwork = 'netw',
                 kOpenSystem = 'osys', kToggleBank = 'atbk',
                 kToggleFullBank = 'atbf';

class MainWindowMenu : public BMenuBar {
public:
  explicit MainWindowMenu(const std::map<uint32, bool> &direct = {});
  void SetMenuPlacement(const std::map<uint32, bool> &direct);

  void SetCollectionRules(const Listi::SavedSearches &, const BMessenger &collection);
  void SetTabDestinations(int64 sourceWindow, int side, int64 tab, bool enabled);
  void SetTransferDirection(const char *direction, const char *estimate = "");
  void SetWorkspace(const WorkspaceLayout &layout, bool quickView);
  void SetFolderTree(bool available, bool visible);
  void SetPreview(const WorkspaceLayout &layout, bool showingQuickView,
                  bool inspectorDetached = false);
  void SetFileActions(int32 viewMode, bool flat, bool canOpenFlatView,
                      bool canSaveClipboard, const std::string &undo, int64 undoStep,
                      const std::string &redo, int64 redoStep);
  void SetFunctionButtonState(bool available, bool requested, bool overflow,
                              bool fullAvailable, bool full);
  void ClearFunctionActions();
  void AddFunctionAction(const WorkspaceAction &action);

private:
  BMenu *AddPersonalMenu(const char *name);
  void ArrangePersonalMenu(BMenu &menu);
  void AddSelectMenu();
  void AddViewMenu();
  BMenu *filesMenu, *listiMenu;
  std::map<uint32, bool> placement;
  std::map<uint32, BMenuItem *> commandItems;

  BMenuItem *saveClipboardTextItem, *saveClipboardImageItem;
  BMenuItem *undoFileItem, *redoFileItem;
  BMenuItem *einnMenu, *askrMenu, *tviskiptMenu, *smidjaMenu;
  BMenuItem *previewMenu, *inspectorDockItem, *quickViewMenu, *flatViewItem, *bankToggle,
            *fullBankToggle, *treeToggle;
  BMenu *tabDestinations, *collectionRules, *collectionSizeRules;
  BMenu *fileView, *compactActions;
};
