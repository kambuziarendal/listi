// SPDX-License-Identifier: MIT
#include "FileListKeyMenuItem.h"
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

const std::vector<Listi::MenuCommand> &Listi::MenuCommands() {
  static const std::vector<MenuCommand> commands = {
      {"Files", "Open and edit", "Open with...", kOpenWith, false, 'O', B_SHIFT_KEY},
      {"Files", "Open and edit", "Open with system application", kOpenSystem, false},
      {"Files", "Open and edit", "View", kView, false, 'V', B_SHIFT_KEY},
      {"Files", "Open and edit", "View as hex", kHexView, false},
      {"Files", "Open and edit", "Edit", kEdit, false, 'E'},
      {"Files", "Open and edit", "Edit in external editor", kEditExternally, false},
      {"Files", "Transfer and clipboard", "Copy", kClipboardCopy, true, 'C'},
      {"Files", "Transfer and clipboard", "Cut", kClipboardCut, true, 'X'},
      {"Files", "Transfer and clipboard", "Paste into active folder", kClipboardPaste, true, 'V'},
      {"Files", "Transfer and clipboard", "Copy to other panel", kCopy, false, 'C', B_SHIFT_KEY},
      {"Files", "Transfer and clipboard", "Move to other panel", kMove, false, 'M'},
      {"Files", "Transfer and clipboard", "Copy to window…", kCopyToWindow, false},
      {"Files", "Transfer and clipboard", "Check before copying…", kCheckCopy, false},
      {"Files", "Transfer and clipboard", "Review references before move…", kReviewBeforeMove, false},
      {"Files", "Transfer and clipboard", "Copy when backup disk reconnects", kDeferCopy, false},
      {"Files", "Transfer and clipboard", "Save clipboard text as file...", kClipboardSaveText, false},
      {"Files", "Transfer and clipboard", "Save clipboard image as PNG...", kClipboardSaveImage, false},
      {"Files", "Transfer and clipboard", "Add to Shelf", Listi::kAddToShelf, false, 'Y', B_SHIFT_KEY},
      {"Files", "Files and folders", "Undo file action", kUndoFileAction, true, 'Z'},
      {"Files", "Files and folders", "Redo file action", kRedoFileAction, true, 'Z', B_SHIFT_KEY},
      {"Files", "Files and folders", "Rename", kRename, true, 'R'},
      {"Files", "Files and folders", "New folder", kMkdir, true, 'N'},
      {"Files", "Files and folders", "Bulk rename...", kBulkRename, false},
      {"Files", "Files and folders", "Duplicate...", kDuplicate, false, 'D', B_SHIFT_KEY},
      {"Files", "Files and folders", "Preview project folder template…", kPreviewProjectTemplate, false},
      {"Files", "Files and folders", "Move to Trash", kDelete, false, 'D'},
      {"Files", "Files and folders", "Restore from Trash", kRestore, false},
      {"Files", "Files and folders", "Delete permanently...", kPermanentDelete, false},
      {"Files", "Archives", "Create archive...", kCreateArchive, false, 'B', B_SHIFT_KEY},
      {"Files", "Archives", "Extract to folder...", kExtractArchive, false, 'E', B_SHIFT_KEY},
      {"Files", "Archives", "Resume archive edits...", kResumeArchiveEdits, false},
      {"Files", "Archives", "Add or replace files...", kAddArchive, false},
      {"Files", "Archives", "Remove selected entries...", kRemoveArchive, false},
      {"Files", "Archives", "Forget archive passwords", 'apfg', false},
      {"Files", "File tools", "Create symbolic link...", kCreateLink, false, 'L', B_SHIFT_KEY},
      {"Files", "File tools", "Create SHA-256 manifest…", kCreateChecksumManifest, false},
      {"Files", "File tools", "Verify SHA-256 manifest", kVerifyChecksumManifest, false},
      {"Files", "File tools", "Create SFV manifest…", kCreateSfvManifest, false},
      {"Files", "File tools", "Verify SFV manifest", kVerifySfvManifest, false},
      {"Files", "File tools", "Split file…", kSplitFile, false},
      {"Files", "File tools", "Combine file parts…", kCombineParts, false},
      {"Files", "File tools", "Export file list…", kExportFileList, false},
      {"Files", "File tools", "File type and icon…", kFileTypeIcon, false},
      {"Files", "File tools", "Properties...", kProperties, false, 'I', B_SHIFT_KEY},
      {"Files", "Media", "Organize media…", Listi::kOrganizeMedia, false},
      {"Files", "Media", "Download subtitles…", Listi::kDownloadSubtitles, false},
      {"Files", "Media", "Media type of current folder…", Listi::kInspectMediaFolder, false},
      {"Files", "Folder history", "Folder history…", Listi::kFolderHistory, false},
      {"Files", "Folder history", "Open saved folder history…", Listi::kOpenSavedFolderHistory, false},
      {"Files", "Folder history", "Automatic history settings…", Listi::kAutomaticHistorySettings, false},
      {"Files", "Windows", "New window", kNewBrowser, false, 'N', B_SHIFT_KEY},
      {"Files", "Windows", "Open in new window", kSelectedBrowser, false},
      {"Files", "Windows", "Close window", B_QUIT_REQUESTED, false, 'W'},
      {"Files", "Windows", "Quit Listi", kQuitListi, false, 'Q'},
      {"Listi", "Panels and folders", "Switch panel", kSwitch, true, 'S'},
      {"Listi", "Panels and folders", "Same folder in other panel", kSame, false, 'S', B_SHIFT_KEY},
      {"Listi", "Panels and folders", "Refresh", kRefresh, true, 'L'},
      {"Listi", "Panels and folders", "Peek inside folder…", kPeekFolder, false},
      {"Listi", "Panels and folders", "Compare folders...", kCompareFolders, false},
      {"Listi", "Panels and folders", "Add to Haiku file panel favorites…", kFilePanelFavorite, false},
      {"Listi", "Panels and folders", "Paste paths as panel…", Listi::kPastePathPanel, false},
      {"Listi", "Panels and folders", "Import selected line-separated path list…", Listi::kImportLineList, false},
      {"Listi", "Panels and folders", "Import selected NUL path list…", Listi::kImportPathList, false},
      {"Listi", "Panels and folders", "Show Shelf", Listi::kShowShelf, false},
      {"Listi", "Search", "Find files...", kSearch, true, 'F', B_SHIFT_KEY},
      {"Listi", "Search", "Filter names", kFilter, false, 'F'},
      {"Listi", "Search", "Find similar files…", kFindSimilar, false},
      {"Listi", "Search", "Offline file catalog...", kOfflineCatalog, false},
      {"Listi", "Search", "Photo calendar…", kPhotoCalendar, false},
      {"Listi", "Search", "Photo calendar including subfolders…", kPhotoCalendarRecursive, false},
      {"Listi", "Connections", "Connect to server...", kNetwork, false, 'K'},
      {"Listi", "Connections", "Sign in to GitHub…", Listi::kGitHubAccount, false},
      {"Listi", "Terminal here", "Active lister", kTerminal, false, 'T'},
      {"Listi", "Terminal here", "Left CLI", Listi::kLeftCLI, false},
      {"Listi", "Terminal here", "Right CLI", Listi::kRightCLI, false},
      {"Listi", "Terminal here", "Detached Listi CLI", Listi::kShowFloatingTerminal, false, 'T', B_SHIFT_KEY},
      {"Listi", "Terminal here", "External terminal window", Listi::kTerminalWindow, false},
      {"Listi", "Terminal dock position", "Below file panels", Listi::kTerminalBelow, false},
      {"Listi", "Terminal dock position", "Right of file panels", Listi::kTerminalBeside, false},
      {"Listi", "Terminal dock position", "Above file panels", Listi::kTerminalAbove, false},
      {"Listi", "Terminal dock position", "Left of file panels", Listi::kTerminalLeft, false},
      {"Listi", "Jobs", "Operations", kShowJobs, true, 'O'},
      {"Listi", "Jobs", "Jobs in all windows…", Listi::kOpenLiveJobs, false},
      {"Listi", "Jobs", "Pending job decisions…", Listi::kOpenDecisions, false},
      {"Listi", "Jobs", "Review saved jobs…", kReviewSavedJobs, false},
      {"Listi", "Jobs", "Review interrupted operations…", kReviewRecovery, false},
      {"Listi", "Preferences", "Settings…", kPreferences, true, ','},
  };
  return commands;
}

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

MainWindowMenu::MainWindowMenu(const std::map<uint32, bool> &direct)
    : BMenuBar("menu"), placement(direct) {
  filesMenu = AddPersonalMenu("Files");
  undoFileItem = filesMenu->FindItem(kUndoFileAction);
  redoFileItem = filesMenu->FindItem(kRedoFileAction);
  undoFileItem->SetEnabled(false);
  redoFileItem->SetEnabled(false);
  saveClipboardTextItem = filesMenu->FindItem(kClipboardSaveText);
  saveClipboardImageItem = filesMenu->FindItem(kClipboardSaveImage);
  AddSelectMenu();
  AddViewMenu();
  listiMenu = AddPersonalMenu("Listi");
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

BMenu *MainWindowMenu::AddPersonalMenu(const char *name) {
  auto *menu = new Listi::ShortcutMenu<BMenu>(name);
  for (const auto &entry : Listi::MenuCommands()) {
    if (strcmp(entry.menu, name) != 0) continue;
    auto *message = new BMessage(entry.command);
    BMenuItem *item;
    if (Listi::WindowKeyFilter::DeleteShortcut(entry.command)) {
      item = new Listi::FileListKeyMenuItem(entry.label, message, entry.shortcut, entry.modifiers);
    } else {
      item = new Listi::ShortcutMenuItem(entry.label, message, entry.shortcut, entry.modifiers);
    }
    commandItems.emplace(entry.command, item);
  }
  ArrangePersonalMenu(*menu);
  AddItem(menu);
  return menu;
}

void MainWindowMenu::ArrangePersonalMenu(BMenu &menu) {
  // Move the actual leaves, not copies: enabled state, custom shortcuts and
  // the history step captured by the undo/redo item must survive regrouping.
  for (const auto &entry : Listi::MenuCommands()) {
    if (strcmp(entry.menu, menu.Name()) != 0) continue;
    auto *item = commandItems.at(entry.command);
    if (item->Menu()) item->Menu()->RemoveItem(item);
  }
  while (auto *wrapper = menu.RemoveItem(int32(0)))
    delete wrapper;

  std::vector<BMenu *> groups;
  for (const auto &entry : Listi::MenuCommands()) {
    if (strcmp(entry.menu, menu.Name()) != 0) continue;
    auto *item = commandItems.at(entry.command);
    const auto choice = placement.find(entry.command);
    const bool direct = choice == placement.end() ? entry.defaultDirect : choice->second;
    if (direct) {
      menu.AddItem(item);
    } else {
      if (groups.empty() || strcmp(groups.back()->Name(), entry.group) != 0)
        groups.push_back(new Listi::ShortcutMenu<BMenu>(entry.group));
      groups.back()->AddItem(item);
    }
  }
  if (menu.CountItems() && !groups.empty())
    menu.AddSeparatorItem();
  for (auto *group : groups)
    menu.AddItem(group);
}

void MainWindowMenu::SetMenuPlacement(const std::map<uint32, bool> &direct) {
  if (direct == placement) return;
  placement = direct;
  ArrangePersonalMenu(*filesMenu);
  ArrangePersonalMenu(*listiMenu);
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

void MainWindowMenu::AddSelectMenu() {
  auto select = new Listi::ShortcutMenu<BMenu>("Select");
  AddCommand(select, "All", kAll, 'A');
  AddCommand(select, "None", kNone, 'A', B_SHIFT_KEY);
  AddCommand(select, "Invert", kInvert, 'I');
  AddCommand(select, "Restore previous selection", kRestorePreviousSelection);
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
