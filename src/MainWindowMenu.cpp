// SPDX-License-Identifier: MIT
#include "ShortcutHintInput.h"
#include "MainWindowMenu.h"
#include "OfflineGuide.h"
#include "MediaFolderKindWindow.h"
#include "MediaOrganizer.h"
#include "SubtitleDownloadWindow.h"
#include "DuplicateReview.h"
#include "CommandPalette.h"
#include "GitHubAccount.h"
#include "WorkspaceSplit.h"
#include "SelectionQuickView.h"
#include "SavedSearches.h"
#include "ShelfCollectionTab.h"
#include "Common.h"
#include "FlatView.h"
#include "PathListPanel.h"
#include "FolderTabs.h"
#include "AlbumWindow.h"
#include "SpokenCommands.h"
#include "FolderPlayer.h"
#include "FolderHistory.h"
#include "AutomaticHistory.h"
#include "MainWindow.h"
#include "LinkedPanels.h"
#include "PaneSidebar.h"
#include "ShelfWindow.h"
#include "WorkspaceActions.h"
#include "WorkspaceEditor.h"
#include "WorkingSets.h"
#include <MenuItem.h>
#include <cstring>
#include <memory>
#include "WindowOverview.h"

namespace {
BMenuItem *AddCommand(BMenu *menu, const char *label, uint32 action,
                      char shortcut = 0, uint32 modifiers = 0) {
  auto *item = new Listi::ShortcutMenuItem(label, new BMessage(action), shortcut, modifiers);
  menu->AddItem(item);
  return item;
}

void SetHistoryItem(BMenuItem &item, const char *fallback,
                    const std::string &label, int64 step) {
  const char *text = label.empty() ? fallback : label.c_str();
  if (strcmp(item.Label(), text))
    item.SetLabel(text);
  BMessage *command = item.Message();
  const bool bound = command->GetInt64("displayedHistoryStep", 0) == step
                     || command->SetInt64("displayedHistoryStep", step) == B_OK;
  item.SetEnabled(!label.empty() && bound);
}
}

MainWindowMenu::MainWindowMenu() : BMenuBar("menu") {
  AddFilesMenu();
  AddSelectMenu();
  AddViewMenu();
  AddListiMenu();
  auto *windows = new Listi::ShortcutMenu<BMenu>("Window");
  AddCommand(windows, "Name window…", Listi::kNameWindow);
  AddCommand(windows, "Use folder name", Listi::kUseFolderName);
  windows->AddSeparatorItem();
  AddCommand(windows, "Save working set…", Listi::kSaveWorkingSet);
  AddCommand(windows, "Open working set…", Listi::kOpenWorkingSet);
  AddCommand(windows, "Open windows…", Listi::kOpenWindowOverview);
  auto *tabs = new Listi::ShortcutMenu<BMenu>("Folder tabs");
  AddCommand(tabs, "New tab here or in selected folder", Listi::kTabNew);
  AddCommand(tabs, "Duplicate tab", Listi::kTabDuplicate);
  AddCommand(tabs, "Previous tab", Listi::kTabPrevious);
  AddCommand(tabs, "Next tab", Listi::kTabNext);
  AddCommand(tabs, "Name tab…", Listi::kTabRename);
  AddCommand(tabs, "Move tab left", Listi::kTabLeft);
  AddCommand(tabs, "Move tab right", Listi::kTabRight);
  AddCommand(windows, "Detach tab to Einn window", Listi::kTabDetach);
  tabDestinations = new Listi::ShortcutMenu<BMenu>("Move tab to window");
  windows->AddItem(tabDestinations);
  AddCommand(tabs, "Close tab", Listi::kTabClose);
  AddCommand(tabs, "Reopen closed tab", Listi::kTabReopen);
  tabs->AddSeparatorItem();
  AddCommand(tabs, "Always show folder tabs", Listi::kTabAlways);
  windows->AddItem(tabs);
  AddItem(windows);
  auto *help = new Listi::ShortcutMenu<BMenu>("Help");
  help->AddItem(Listi::MakeOfflineGuideMenu());
  AddCommand(help, "About Listi…", kAboutListi);
  AddCommand(help, "Layout introduction…", Listi::kShowLayoutGuide);
  AddItem(help);
}

void MainWindowMenu::SetTabDestinations(int64 sourceWindow, int side, int64 tab, bool enabled) {
  while (auto *item = tabDestinations->RemoveItem(int32(0)))
    delete item;
  if (enabled) {
    for (const auto &choice : Listi::WorkingSetChoices()) {
      if (choice.id == sourceWindow)
        continue;
      auto *message = new BMessage(kMoveTabToWindow);
      message->AddMessenger("destination", choice.target);
      message->AddInt32("pane", side);
      message->AddInt64("tab", tab);
      tabDestinations->AddItem(new BMenuItem(choice.label.c_str(), message));
    }
  }
  tabDestinations->SetEnabled(tabDestinations->CountItems() > 0);
}

void MainWindowMenu::AddFilesMenu() {
  auto files = new Listi::ShortcutMenu<BMenu>("Files");
  AddCommand(files, "New window", kNewBrowser, 'N', B_SHIFT_KEY);
  AddCommand(files, "Open in new window", kSelectedBrowser);
  files->AddSeparatorItem();
  undoFileItem = AddCommand(files, "Undo file action", kUndoFileAction, 'Z');
  redoFileItem = AddCommand(files, "Redo file action", kRedoFileAction, 'Z', B_SHIFT_KEY);
  undoFileItem->SetEnabled(false);
  redoFileItem->SetEnabled(false);
  files->AddSeparatorItem();
  AddCommand(files, "Copy", kClipboardCopy, 'C');
  AddCommand(files, "Cut", kClipboardCut, 'X');
  AddCommand(files, "Paste into active folder", kClipboardPaste, 'V');
  auto clipboard = new Listi::ShortcutMenu<BMenu>("Save clipboard as");
  saveClipboardTextItem = AddCommand(clipboard, "Save clipboard text as file...", kClipboardSaveText);
  saveClipboardImageItem = AddCommand(clipboard, "Save clipboard image as PNG...", kClipboardSaveImage);
  files->AddItem(clipboard);
  files->AddSeparatorItem();
  AddCommand(files, "View", kView, 'V', B_SHIFT_KEY);
  AddCommand(files, "View as hex", kHexView);
  AddCommand(files, "Edit", kEdit, 'E');
  AddCommand(files, "Edit in external editor", kEditExternally);
  AddCommand(files, "Copy to window…", kCopyToWindow);
  AddCommand(files, "Copy when backup disk reconnects", kDeferCopy);
  AddCommand(files, "Check before copying…", kCheckCopy);
  AddCommand(files, "Copy to other panel", kCopy, 'C', B_SHIFT_KEY);
  AddCommand(files, "Review references before move…", kReviewBeforeMove);
  AddCommand(files, "Move to other panel", kMove, 'M');
  AddCommand(files, "Rename", kRename, 'R');
  AddCommand(files, "Bulk rename...", kBulkRename);
  AddCommand(files, "Preview project folder template…", kPreviewProjectTemplate);
  AddCommand(files, "New folder", kMkdir, 'N');
  AddCommand(files, "Move to Trash", kDelete, 'D');
  AddCommand(files, "Restore from Trash", kRestore);
  AddCommand(files, "Organize media…", Listi::kOrganizeMedia);
  AddCommand(files, "Download subtitles…", Listi::kDownloadSubtitles);
  AddCommand(files, "Media type of current folder…", Listi::kInspectMediaFolder);
  AddCommand(files, "Folder history…", Listi::kFolderHistory);
  AddCommand(files, "Open saved folder history…", Listi::kOpenSavedFolderHistory);
  AddCommand(files, "Automatic history settings…", Listi::kAutomaticHistorySettings);
  AddCommand(files, "Delete permanently...", kPermanentDelete);
  AddCommand(files, "Open with...", kOpenWith, 'O', B_SHIFT_KEY);
  AddCommand(files, "Open with system application", kOpenSystem);
  AddCommand(files, "Add to Shelf", Listi::kAddToShelf, 'Y', B_SHIFT_KEY);
  auto more = new Listi::ShortcutMenu<BMenu>("More file actions");
  AddCommand(more, "Duplicate...", kDuplicate, 'D', B_SHIFT_KEY);
  AddCommand(more, "Create symbolic link...", kCreateLink, 'L', B_SHIFT_KEY);
  files->AddItem(more);
  auto archives = new Listi::ShortcutMenu<BMenu>("Archives");
  AddCommand(archives, "Create archive...", kCreateArchive, 'B', B_SHIFT_KEY);
  AddCommand(archives, "Extract to folder...", kExtractArchive, 'E', B_SHIFT_KEY);
  AddCommand(archives, "Resume archive edits...", kResumeArchiveEdits);
  AddCommand(archives, "Add or replace files...", kAddArchive);
  AddCommand(archives, "Remove selected entries...", kRemoveArchive);
  archives->AddSeparatorItem();
  AddCommand(archives, "Forget archive passwords", 'apfg');
  files->AddItem(archives);
  AddCommand(files, "Create SHA-256 manifest…", kCreateChecksumManifest);
  AddCommand(files, "Verify SHA-256 manifest", kVerifyChecksumManifest);
  AddCommand(files, "Create SFV manifest…", kCreateSfvManifest);
  AddCommand(files, "Verify SFV manifest", kVerifySfvManifest);
  AddCommand(files, "Split file…", kSplitFile);
  AddCommand(files, "Combine file parts…", kCombineParts);
  AddCommand(files, "Export file list…", kExportFileList);
  AddCommand(files, "File type and icon…", kFileTypeIcon);
  AddCommand(files, "Properties...", kProperties, 'I', B_SHIFT_KEY);
  files->AddSeparatorItem();
  AddCommand(files, "Close window", B_QUIT_REQUESTED, 'W');
  AddCommand(files, "Quit Listi", kQuitListi, 'Q');
  AddItem(files);
}

void MainWindowMenu::AddSelectMenu() {
  auto select = new Listi::ShortcutMenu<BMenu>("Select");
  AddCommand(select, "All", kAll, 'A');
  AddCommand(select, "None", kNone, 'A', B_SHIFT_KEY);
  AddCommand(select, "Invert", kInvert, 'I');
  AddCommand(select, "Same file type", kSelectType);
  AddCommand(select, "DNG family from DNG or JPEG (with XMP)", kSelectDngFamily);
  AddCommand(select, "By pattern…", kSelectPattern);
  AddCommand(select, "Use filter as selection", kSelectFilter);
  collectionRules = new BMenu("Apply saved name rule");
  collectionRules->SetEnabled(false);
  select->AddItem(collectionRules);
  collectionSizeRules = new BMenu("Apply saved size rule");
  collectionSizeRules->SetEnabled(false);
  select->AddItem(collectionSizeRules);
  AddItem(select);
}

void MainWindowMenu::SetCollectionRules(const Listi::SavedSearches &searches,
                                        const BMessenger &collection) {
  for (auto *menu : {collectionRules, collectionSizeRules})
    while (auto *item = menu->RemoveItem(int32(0)))
      delete item;
  if (collection.IsValid()) {
    for (const auto &rule : searches.Items()) {
      const bool sizeRule = rule.IsCollectionSizeRule();
      if (!sizeRule && !rule.IsCollectionNameRule()) continue;
      BMessage criteria;
      auto command = std::make_unique<BMessage>(Listi::kApplyCollectionRule);
      if (!rule.WriteTo(criteria) || command->AddMessage("rule", &criteria) != B_OK ||
          command->AddMessenger("collection", collection) != B_OK) continue;
      auto *menu = sizeRule ? collectionSizeRules : collectionRules;
      menu->AddItem(new BMenuItem(rule.name.c_str(), command.release()));
    }
  }
  collectionRules->SetEnabled(collectionRules->CountItems() > 0);
  collectionSizeRules->SetEnabled(collectionSizeRules->CountItems() > 0);
}

void MainWindowMenu::AddViewMenu() {
  auto viewMenu = new Listi::ShortcutMenu<BMenu>("View");
  AddCommand(viewMenu, "Command palette…", Listi::kCommandPalette, 'K', B_SHIFT_KEY);
  auto workspace = new Listi::ShortcutMenu<BMenu>("Workspace");
  auto einnMessage = new BMessage(kWorkspace);
  einnMessage->AddInt32("workspace", int32(Workspace::einn));
  auto askrMessage = new BMessage(kWorkspace);
  askrMessage->AddInt32("workspace", int32(Workspace::askr));
  auto smidjaMessage = new BMessage(kWorkspace);
  smidjaMessage->AddInt32("workspace", int32(Workspace::smidja));
  askrMenu = new BMenuItem(WorkspaceMenuLabel(Workspace::askr), askrMessage);
  einnMenu = new BMenuItem(WorkspaceMenuLabel(Workspace::einn), einnMessage);
  tviskiptMenu = new BMenuItem(WorkspaceMenuLabel(Workspace::tviskipt),
                               new BMessage(kWorkspace));
  smidjaMenu =
      new BMenuItem(WorkspaceMenuLabel(Workspace::smidja), smidjaMessage);
  workspace->AddItem(einnMenu);
  workspace->AddItem(askrMenu);
  workspace->AddItem(tviskiptMenu);
  workspace->AddItem(smidjaMenu);
  workspace->AddSeparatorItem();
  AddCommand(workspace, "Customize workspace…", kOpenWorkspaceEditor);
  viewMenu->AddItem(workspace);
  AddCommand(viewMenu, "File board…", kFileBoard);
  AddCommand(viewMenu, Listi::LinkPanelLabel(), Listi::kLinkPanelRoots);
  AddCommand(viewMenu, Listi::ReturnRootsLabel(), Listi::kReturnLinkedRoots);
  AddCommand(viewMenu, "Compare folders...", kCompareFolders);
  AddCommand(viewMenu, "Inspect selected file pair…", kInspectFilePair);
  AddCommand(viewMenu, "Find duplicate files…", Listi::kFindDuplicates);
  previewMenu = AddCommand(viewMenu, "Inspector panel", kPreviewToggle, 'P');
  inspectorDockItem = AddCommand(viewMenu, "Detach Inspector", Listi::kDetachInspector);
  quickViewMenu = AddCommand(viewMenu, "Quick view", kQuickView, 'P', B_SHIFT_KEY);
  AddCommand(viewMenu, "Browse selection in Quick view…", Listi::kBrowseSelection);
  treeToggle = AddCommand(viewMenu, "Folder tree", kToggleTree);
  viewMenu->AddSeparatorItem();
  fileView = new Listi::ShortcutMenu<BMenu>("Active pane view");
  for (int32 i = 0; i < ViewModeCount; ++i) {
    auto choice = new BMessage(kGridMode);
    choice->AddInt32("mode", i);
    fileView->AddItem(new BMenuItem(ViewModeLabel(i), choice));
  }
  flatViewItem = AddCommand(fileView, ViewModeLabel(FlatMode), Listi::kFlatView);
  auto resetView = new BMessage(kGridMode);
  resetView->AddInt32("mode", -1);
  fileView->AddSeparatorItem();
  fileView->AddItem(new BMenuItem("Use workspace default", resetView));
  viewMenu->AddItem(fileView);
  AddCommand(viewMenu, "Play from this folder…", Listi::kFolderPlay);
  AddCommand(viewMenu, "Album view…", Listi::kAlbumView);
  AddCommand(viewMenu, "Audiobooks…", Listi::kAudiobooksView);
  AddCommand(viewMenu, "Podcasts…", Listi::kPodcastsView);
  AddCommand(viewMenu, "Music columns (Artist, Title, Album, Track)", kMusicColumns)->SetEnabled(false);
  AddCommand(viewMenu, "Mail columns (Sender, Subject, Date)", kMailColumns)->SetEnabled(false);
  bankToggle = AddCommand(viewMenu, "Show function buttons", kToggleBank);
  fullBankToggle = AddCommand(viewMenu, "Full action buttons", kToggleFullBank);
  compactActions = new Listi::ShortcutMenu<BMenu>("Function actions");
  viewMenu->AddItem(compactActions);
  AddItem(viewMenu);
}

void MainWindowMenu::AddListiMenu() {
  auto view = new Listi::ShortcutMenu<BMenu>("Listi");
  AddCommand(view, "Switch panel", kSwitch, 'S');
  AddCommand(view, "Same folder in other panel", kSame, 'S', B_SHIFT_KEY);
  AddCommand(view, "Sign in to GitHub…", Listi::kGitHubAccount);
  AddCommand(view, "Connect to server...", kNetwork, 'K');
  AddCommand(view, "Add to Haiku file panel favorites…", kFilePanelFavorite);
  AddCommand(view, "Refresh", kRefresh, 'L');
  AddCommand(view, "Filter names", kFilter, 'F');
  AddCommand(view, "Find files...", kSearch, 'F', B_SHIFT_KEY);
  AddCommand(view, "Offline file catalog...", kOfflineCatalog);
  AddCommand(view, "Find similar files…", kFindSimilar);
  AddCommand(view, "Paste paths as panel…", Listi::kPastePathPanel);
  AddCommand(view, "Import selected line-separated path list…", Listi::kImportLineList);
  AddCommand(view, "Import selected NUL path list…", Listi::kImportPathList);
  AddCommand(view, "Compare folders...", kCompareFolders);
  auto terminalMenu = new Listi::ShortcutMenu<BMenu>("Terminal here");
  AddCommand(terminalMenu, "Active lister", kTerminal, 'T');
  AddCommand(terminalMenu, "Left CLI", Listi::kLeftCLI);
  AddCommand(terminalMenu, "Right CLI", Listi::kRightCLI);
  terminalMenu->AddSeparatorItem();
  auto dockMenu = new Listi::ShortcutMenu<BMenu>("Dock position");
  AddCommand(dockMenu, "Below file panels", Listi::kTerminalBelow);
  AddCommand(dockMenu, "Right of file panels", Listi::kTerminalBeside);
  AddCommand(dockMenu, "Above file panels", Listi::kTerminalAbove);
  AddCommand(dockMenu, "Left of file panels", Listi::kTerminalLeft);
  terminalMenu->AddItem(dockMenu);
  AddCommand(terminalMenu, "Detached Listi CLI", Listi::kShowFloatingTerminal, 'T', B_SHIFT_KEY);
  AddCommand(terminalMenu, "External terminal window", Listi::kTerminalWindow);
  view->AddItem(terminalMenu);
  AddCommand(view, "Peek inside folder…", kPeekFolder);
  AddCommand(view, "Photo calendar…", kPhotoCalendar);
  AddCommand(view, "Photo calendar including subfolders…", kPhotoCalendarRecursive);
  AddCommand(view, "Operations", kShowJobs, 'O');
  AddCommand(view, "Jobs in all windows…", Listi::kOpenLiveJobs);
  AddCommand(view, "Pending job decisions…", Listi::kOpenDecisions);
  AddCommand(view, "Review saved jobs…", kReviewSavedJobs);
  AddCommand(view, "Review interrupted operations…", kReviewRecovery);
  AddCommand(view, "Show Shelf", Listi::kShowShelf);
  view->AddSeparatorItem();
  AddCommand(view, "Settings…", kPreferences, ',');
  AddItem(view);
}

void MainWindowMenu::SetTransferDirection(const char *direction, const char *estimate) {
  for (auto action : {kCopy, kMove}) {
    if (auto item = FindItem(action)) {
      BString label(action == kCopy ? "Copy" : "Move");
      if (direction)
        label << ' ' << direction;
      else
        label << " to other panel";
      if (action == kCopy && *estimate) label << " · " << estimate;
      if (label != item->Label())
        item->SetLabel(label);
      const bool available = direction != nullptr;
      if (item->IsEnabled() != available)
        item->SetEnabled(available);
    }
  }
}

void MainWindowMenu::SetWorkspace(const WorkspaceLayout &layout, bool quickView) {
  for (auto command : {Listi::kTerminalBeside, Listi::kTerminalLeft})
    if (auto item = FindItem(command))
      item->SetEnabled(!layout.IsEinn());
  if (auto item = FindItem(kSame))
    item->SetEnabled(!layout.SinglePane());
  if (auto item = FindItem(kSwitch)) {
    const bool treeFocus = layout.workspace == Workspace::askr;
    item->SetLabel(treeFocus ? "Switch tree/list focus" : "Switch panel");
    item->SetEnabled(!quickView && (treeFocus || !layout.SinglePane()));
  }
  if (auto item = FindItem(kFilter))
    item->SetEnabled(!layout.IsEinn());
  einnMenu->SetMarked(layout.IsEinn());
  askrMenu->SetMarked(layout.workspace == Workspace::askr);
  tviskiptMenu->SetMarked(layout.workspace == Workspace::tviskipt);
  smidjaMenu->SetMarked(layout.IsSmidja());
}

void MainWindowMenu::SetFolderTree(bool available, bool visible) {
  treeToggle->SetEnabled(available);
  treeToggle->SetMarked(available && visible);
}

void MainWindowMenu::SetPreview(const WorkspaceLayout &layout, bool showingQuickView,
                                bool inspectorDetached) {
  quickViewMenu->SetMarked(showingQuickView);
  previewMenu->SetMarked(!inspectorDetached && layout.Preview() && !layout.SinglePane());
  previewMenu->SetEnabled(!inspectorDetached && !showingQuickView && !layout.SinglePane());
  inspectorDockItem->SetLabel(inspectorDetached ? "Dock Inspector" : "Detach Inspector");
  inspectorDockItem->Message()->what = inspectorDetached ? Listi::kDockInspector
                                                        : Listi::kDetachInspector;
}

void MainWindowMenu::SetFileActions(int32 viewMode, bool flat, bool canOpenFlatView,
                                    bool canSaveClipboard, const std::string &undo, int64 undoStep,
                                    const std::string &redo, int64 redoStep) {
  for (int32 i = 0; i < ViewModeCount; ++i)
    fileView->ItemAt(i)->SetMarked(!flat && i == viewMode);
  flatViewItem->SetMarked(flat);
  flatViewItem->SetEnabled(canOpenFlatView);
  saveClipboardTextItem->SetEnabled(canSaveClipboard);
  saveClipboardImageItem->SetEnabled(canSaveClipboard);
  SetHistoryItem(*undoFileItem, "Undo file action", undo, undoStep);
  SetHistoryItem(*redoFileItem, "Redo file action", redo, redoStep);
}

void MainWindowMenu::SetFunctionButtonState(bool available, bool requested, bool overflow,
                                           bool fullAvailable, bool full) {
  bankToggle->SetEnabled(available);
  bankToggle->SetMarked(available && requested);
  fullBankToggle->SetEnabled(fullAvailable);
  fullBankToggle->SetMarked(fullAvailable && full);
  compactActions->Superitem()->SetEnabled(overflow);
}

void MainWindowMenu::ClearFunctionActions() {
  while (auto *item = compactActions->RemoveItem(int32(0)))
    delete item;
}

void MainWindowMenu::AddFunctionAction(const WorkspaceAction &action) {
  AddCommand(compactActions, action.description, action.message);
}
