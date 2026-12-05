// SPDX-License-Identifier: MIT
#pragma once
#include <MenuBar.h>
#include <string>

constexpr uint32 kMoveTabToWindow = 'mtow';

class BMessenger;
namespace Listi { class SavedSearches; }
struct WorkspaceAction;
struct WorkspaceLayout;

constexpr uint32 kResumeArchiveEdits = 'ared', kEditExternally = 'edex',
                 kNetwork = 'netw',
                 kOpenSystem = 'osys', kToggleBank = 'atbk',
                 kToggleFullBank = 'atbf';

class MainWindowMenu : public BMenuBar {
public:
  MainWindowMenu();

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
  void AddFilesMenu();
  void AddSelectMenu();
  void AddViewMenu();
  void AddListiMenu();

  BMenuItem *saveClipboardTextItem, *saveClipboardImageItem;
  BMenuItem *undoFileItem, *redoFileItem;
  BMenuItem *einnMenu, *askrMenu, *tviskiptMenu, *smidjaMenu;
  BMenuItem *previewMenu, *inspectorDockItem, *quickViewMenu, *flatViewItem, *bankToggle,
            *fullBankToggle, *treeToggle;
  BMenu *tabDestinations, *collectionRules, *collectionSizeRules;
  BMenu *fileView, *compactActions;
};
