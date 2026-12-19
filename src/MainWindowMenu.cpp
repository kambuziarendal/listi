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
#include "FilmBrowser.h"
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
#include <Catalog.h>

#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "MainWindowMenu"


const std::vector<Listi::MenuCommand> &Listi::MenuCommands() {
  static const auto *commands = new std::vector<MenuCommand>{
      {"Files", B_TRANSLATE("Open and edit"), B_TRANSLATE("Open with..."), kOpenWith, false, 'O', B_SHIFT_KEY},
      {"Files", B_TRANSLATE("Open and edit"), B_TRANSLATE("Open with system application"), kOpenSystem, false},
      {"Files", B_TRANSLATE("Open and edit"), B_TRANSLATE("View"), kView, false, 'V', B_SHIFT_KEY},
      {"Files", B_TRANSLATE("Open and edit"), B_TRANSLATE("View as hex"), kHexView, false},
      {"Files", B_TRANSLATE("Open and edit"), B_TRANSLATE("Edit"), kEdit, false, 'E'},
      {"Files", B_TRANSLATE("Open and edit"), B_TRANSLATE("Edit in external editor"), kEditExternally, false},
      {"Files", B_TRANSLATE("Transfer and clipboard"), B_TRANSLATE("Copy"), kClipboardCopy, true, 'C'},
      {"Files", B_TRANSLATE("Transfer and clipboard"), B_TRANSLATE("Cut"), kClipboardCut, true, 'X'},
      {"Files", B_TRANSLATE("Transfer and clipboard"), B_TRANSLATE("Paste into active folder"), kClipboardPaste, true, 'V'},
      {"Files", B_TRANSLATE("Transfer and clipboard"), B_TRANSLATE("Copy to other panel"), kCopy, false, 'C', B_SHIFT_KEY},
      {"Files", B_TRANSLATE("Transfer and clipboard"), B_TRANSLATE("Move to other panel"), kMove, false, 'M'},
      {"Files", B_TRANSLATE("Transfer and clipboard"), B_TRANSLATE("Copy to window…"), kCopyToWindow, false},
      {"Files", B_TRANSLATE("Transfer and clipboard"), B_TRANSLATE("Check before copying…"), kCheckCopy, false},
      {"Files", B_TRANSLATE("Transfer and clipboard"), B_TRANSLATE("Review references before move…"), kReviewBeforeMove, false},
      {"Files", B_TRANSLATE("Transfer and clipboard"), B_TRANSLATE("Copy when backup disk reconnects"), kDeferCopy, false},
      {"Files", B_TRANSLATE("Transfer and clipboard"), B_TRANSLATE("Save clipboard text as file..."), kClipboardSaveText, false},
      {"Files", B_TRANSLATE("Transfer and clipboard"), B_TRANSLATE("Save clipboard image as PNG..."), kClipboardSaveImage, false},
      {"Files", B_TRANSLATE("Transfer and clipboard"), B_TRANSLATE("Add to Shelf"), Listi::kAddToShelf, false, 'Y', B_SHIFT_KEY},
      {"Files", B_TRANSLATE("Files and folders"), B_TRANSLATE("Undo file action"), kUndoFileAction, true, 'Z'},
      {"Files", B_TRANSLATE("Files and folders"), B_TRANSLATE("Redo file action"), kRedoFileAction, true, 'Z', B_SHIFT_KEY},
      {"Files", B_TRANSLATE("Files and folders"), B_TRANSLATE("Rename"), kRename, true, 'R'},
      {"Files", B_TRANSLATE("Files and folders"), B_TRANSLATE("New folder"), kMkdir, true, 'N'},
      {"Files", B_TRANSLATE("Files and folders"), B_TRANSLATE("Bulk rename..."), kBulkRename, false},
      {"Files", B_TRANSLATE("Files and folders"), B_TRANSLATE("Duplicate..."), kDuplicate, false, 'D', B_SHIFT_KEY},
      {"Files", B_TRANSLATE("Files and folders"), B_TRANSLATE("Preview project folder template…"), kPreviewProjectTemplate, false},
      {"Files", B_TRANSLATE("Files and folders"), B_TRANSLATE("Move to Trash"), kDelete, false, 'D'},
      {"Files", B_TRANSLATE("Files and folders"), B_TRANSLATE("Restore from Trash"), kRestore, false},
      {"Files", B_TRANSLATE("Files and folders"), B_TRANSLATE("Delete permanently..."), kPermanentDelete, false},
      {"Files", B_TRANSLATE("Archives"), B_TRANSLATE("Create archive..."), kCreateArchive, false, 'B', B_SHIFT_KEY},
      {"Files", B_TRANSLATE("Archives"), B_TRANSLATE("Extract to folder..."), kExtractArchive, false, 'E', B_SHIFT_KEY},
      {"Files", B_TRANSLATE("Archives"), B_TRANSLATE("Resume archive edits..."), kResumeArchiveEdits, false},
      {"Files", B_TRANSLATE("Archives"), B_TRANSLATE("Add or replace files..."), kAddArchive, false},
      {"Files", B_TRANSLATE("Archives"), B_TRANSLATE("Remove selected entries..."), kRemoveArchive, false},
      {"Files", B_TRANSLATE("Archives"), B_TRANSLATE("Forget archive passwords"), 'apfg', false},
      {"Files", B_TRANSLATE("File tools"), B_TRANSLATE("Create symbolic link..."), kCreateLink, false, 'L', B_SHIFT_KEY},
      {"Files", B_TRANSLATE("File tools"), B_TRANSLATE("Create SHA-256 manifest…"), kCreateChecksumManifest, false},
      {"Files", B_TRANSLATE("File tools"), B_TRANSLATE("Verify SHA-256 manifest"), kVerifyChecksumManifest, false},
      {"Files", B_TRANSLATE("File tools"), B_TRANSLATE("Create SFV manifest…"), kCreateSfvManifest, false},
      {"Files", B_TRANSLATE("File tools"), B_TRANSLATE("Verify SFV manifest"), kVerifySfvManifest, false},
      {"Files", B_TRANSLATE("File tools"), B_TRANSLATE("Split file…"), kSplitFile, false},
      {"Files", B_TRANSLATE("File tools"), B_TRANSLATE("Combine file parts…"), kCombineParts, false},
      {"Files", B_TRANSLATE("File tools"), B_TRANSLATE("Export file list…"), kExportFileList, false},
      {"Files", B_TRANSLATE("File tools"), B_TRANSLATE("File type and icon…"), kFileTypeIcon, false},
      {"Files", B_TRANSLATE("File tools"), B_TRANSLATE("Properties..."), kProperties, false, 'I', B_SHIFT_KEY},
      {"Files", B_TRANSLATE("Media"), B_TRANSLATE("Organize media…"), Listi::kOrganizeMedia, false},
      {"Files", B_TRANSLATE("Media"), B_TRANSLATE("Download subtitles…"), Listi::kDownloadSubtitles, false},
      {"Files", B_TRANSLATE("Media"), B_TRANSLATE("Media type of current folder…"), Listi::kInspectMediaFolder, false},
      {"Files", B_TRANSLATE("Folder history"), B_TRANSLATE("Folder history…"), Listi::kFolderHistory, false},
      {"Files", B_TRANSLATE("Folder history"), B_TRANSLATE("Open saved folder history…"), Listi::kOpenSavedFolderHistory, false},
      {"Files", B_TRANSLATE("Folder history"), B_TRANSLATE("Automatic history settings…"), Listi::kAutomaticHistorySettings, false},
      {"Files", B_TRANSLATE("Windows"), B_TRANSLATE("New window"), kNewBrowser, false, 'N', B_SHIFT_KEY},
      {"Files", B_TRANSLATE("Windows"), B_TRANSLATE("Open in new window"), kSelectedBrowser, false},
      {"Files", B_TRANSLATE("Windows"), B_TRANSLATE("Close window"), B_QUIT_REQUESTED, false, 'W'},
      {"Files", B_TRANSLATE("Windows"), B_TRANSLATE("Quit Listi"), kQuitListi, false, 'Q'},
      {"Listi", B_TRANSLATE("Panels and folders"), B_TRANSLATE("Switch panel"), kSwitch, true, 'S'},
      {"Listi", B_TRANSLATE("Panels and folders"), B_TRANSLATE("Same folder in other panel"), kSame, false, 'S', B_SHIFT_KEY},
      {"Listi", B_TRANSLATE("Panels and folders"), B_TRANSLATE("Refresh"), kRefresh, true, 'L'},
      {"Listi", B_TRANSLATE("Panels and folders"), B_TRANSLATE("Peek inside folder…"), kPeekFolder, false},
      {"Listi", B_TRANSLATE("Panels and folders"), B_TRANSLATE("Compare folders..."), kCompareFolders, false},
      {"Listi", B_TRANSLATE("Panels and folders"), B_TRANSLATE("Add to Haiku file panel favorites…"), kFilePanelFavorite, false},
      {"Listi", B_TRANSLATE("Panels and folders"), B_TRANSLATE("Paste paths as panel…"), Listi::kPastePathPanel, false},
      {"Listi", B_TRANSLATE("Panels and folders"), B_TRANSLATE("Import selected line-separated path list…"), Listi::kImportLineList, false},
      {"Listi", B_TRANSLATE("Panels and folders"), B_TRANSLATE("Import selected NUL path list…"), Listi::kImportPathList, false},
      {"Listi", B_TRANSLATE("Panels and folders"), B_TRANSLATE("Show Shelf"), Listi::kShowShelf, false},
      {"Listi", B_TRANSLATE("Search"), B_TRANSLATE("Find files..."), kSearch, true, 'F', B_SHIFT_KEY},
      {"Listi", B_TRANSLATE("Search"), B_TRANSLATE("Filter names"), kFilter, false, 'F'},
      {"Listi", B_TRANSLATE("Search"), B_TRANSLATE("Find similar files…"), kFindSimilar, false},
      {"Listi", B_TRANSLATE("Search"), B_TRANSLATE("Offline file catalog..."), kOfflineCatalog, false},
      {"Listi", B_TRANSLATE("Search"), B_TRANSLATE("Photo calendar…"), kPhotoCalendar, false},
      {"Listi", B_TRANSLATE("Search"), B_TRANSLATE("Photo calendar including subfolders…"), kPhotoCalendarRecursive, false},
      {"Listi", B_TRANSLATE("Connections"), B_TRANSLATE("Connect to server..."), kNetwork, false, 'K'},
      {"Listi", B_TRANSLATE("Connections"), B_TRANSLATE("Sign in to GitHub…"), Listi::kGitHubAccount, false},
      {"Listi", B_TRANSLATE("Terminal here"), B_TRANSLATE("Active lister"), kTerminal, false, 'T'},
      {"Listi", B_TRANSLATE("Terminal here"), B_TRANSLATE("Left CLI"), Listi::kLeftCLI, false},
      {"Listi", B_TRANSLATE("Terminal here"), B_TRANSLATE("Right CLI"), Listi::kRightCLI, false},
      {"Listi", B_TRANSLATE("Terminal here"), B_TRANSLATE("Detached Listi CLI"), Listi::kShowFloatingTerminal, false, 'T', B_SHIFT_KEY},
      {"Listi", B_TRANSLATE("Terminal here"), B_TRANSLATE("External terminal window"), Listi::kTerminalWindow, false},
      {"Listi", B_TRANSLATE("Terminal dock position"), B_TRANSLATE("Below file panels"), Listi::kTerminalBelow, false},
      {"Listi", B_TRANSLATE("Terminal dock position"), B_TRANSLATE("Right of file panels"), Listi::kTerminalBeside, false},
      {"Listi", B_TRANSLATE("Terminal dock position"), B_TRANSLATE("Above file panels"), Listi::kTerminalAbove, false},
      {"Listi", B_TRANSLATE("Terminal dock position"), B_TRANSLATE("Left of file panels"), Listi::kTerminalLeft, false},
      {"Listi", B_TRANSLATE("Jobs"), B_TRANSLATE("Operations"), kShowJobs, true, 'O'},
      {"Listi", B_TRANSLATE("Jobs"), B_TRANSLATE("Jobs in all windows…"), Listi::kOpenLiveJobs, false},
      {"Listi", B_TRANSLATE("Jobs"), B_TRANSLATE("Pending job decisions…"), Listi::kOpenDecisions, false},
      {"Listi", B_TRANSLATE("Jobs"), B_TRANSLATE("Review saved jobs…"), kReviewSavedJobs, false},
      {"Listi", B_TRANSLATE("Jobs"), B_TRANSLATE("Review interrupted operations…"), kReviewRecovery, false},
      {"Listi", B_TRANSLATE("Preferences"), B_TRANSLATE("Settings…"), kPreferences, true, ','},
  };
  return *commands;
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
  auto *windows = new Listi::ShortcutMenu<BMenu>(B_TRANSLATE("Window"));
  AddCommand(windows, B_TRANSLATE("Name window…"), Listi::kNameWindow);
  AddCommand(windows, B_TRANSLATE("Use folder name"), Listi::kUseFolderName);
  windows->AddSeparatorItem();
  AddCommand(windows, B_TRANSLATE("Save working set…"), Listi::kSaveWorkingSet);
  AddCommand(windows, B_TRANSLATE("Open working set…"), Listi::kOpenWorkingSet);
  AddCommand(windows, B_TRANSLATE("Open windows…"), Listi::kOpenWindowOverview);
  auto *tabs = new Listi::ShortcutMenu<BMenu>(B_TRANSLATE("Folder tabs"));
  AddCommand(tabs, B_TRANSLATE("New tab here or in selected folder"), Listi::kTabNew);
  AddCommand(tabs, B_TRANSLATE("Duplicate tab"), Listi::kTabDuplicate);
  AddCommand(tabs, B_TRANSLATE("Previous tab"), Listi::kTabPrevious);
  AddCommand(tabs, B_TRANSLATE("Next tab"), Listi::kTabNext);
  AddCommand(tabs, B_TRANSLATE("Name tab…"), Listi::kTabRename);
  AddCommand(tabs, B_TRANSLATE("Move tab left"), Listi::kTabLeft);
  AddCommand(tabs, B_TRANSLATE("Move tab right"), Listi::kTabRight);
  AddCommand(windows, B_TRANSLATE("Detach tab to Single window"), Listi::kTabDetach);
  tabDestinations = new Listi::ShortcutMenu<BMenu>(B_TRANSLATE("Move tab to window"));
  windows->AddItem(tabDestinations);
  AddCommand(tabs, B_TRANSLATE("Close tab"), Listi::kTabClose);
  AddCommand(tabs, B_TRANSLATE("Reopen closed tab"), Listi::kTabReopen);
  tabs->AddSeparatorItem();
  AddCommand(tabs, B_TRANSLATE("Always show folder tabs"), Listi::kTabAlways);
  windows->AddItem(tabs);
  AddItem(windows);
  auto *help = new Listi::ShortcutMenu<BMenu>(B_TRANSLATE("Help"));
  help->AddItem(Listi::MakeOfflineGuideMenu());
  AddCommand(help, B_TRANSLATE("About Listi…"), kAboutListi);
  AddCommand(help, B_TRANSLATE("Layout introduction…"), Listi::kShowLayoutGuide);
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
  auto select = new Listi::ShortcutMenu<BMenu>(B_TRANSLATE("Select"));
  AddCommand(select, B_TRANSLATE("All"), kAll, 'A');
  AddCommand(select, B_TRANSLATE("None"), kNone, 'A', B_SHIFT_KEY);
  AddCommand(select, B_TRANSLATE("Invert"), kInvert, 'I');
  AddCommand(select, B_TRANSLATE("Restore previous selection"), kRestorePreviousSelection);
  AddCommand(select, B_TRANSLATE("Same file type"), kSelectType);
  AddCommand(select, B_TRANSLATE("DNG family from DNG or JPEG (with XMP)"), kSelectDngFamily);
  AddCommand(select, B_TRANSLATE("By pattern…"), kSelectPattern);
  AddCommand(select, B_TRANSLATE("Use filter as selection"), kSelectFilter);
  collectionRules = new BMenu(B_TRANSLATE("Apply saved name rule"));
  collectionRules->SetEnabled(false);
  select->AddItem(collectionRules);
  collectionSizeRules = new BMenu(B_TRANSLATE("Apply saved size rule"));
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
  auto viewMenu = new Listi::ShortcutMenu<BMenu>(B_TRANSLATE("View"));
  AddCommand(viewMenu, B_TRANSLATE("Command palette…"), Listi::kCommandPalette, 'K', B_SHIFT_KEY);
  auto workspace = new Listi::ShortcutMenu<BMenu>(B_TRANSLATE("Workspace"));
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
  AddCommand(workspace, B_TRANSLATE("Customize workspace…"), kOpenWorkspaceEditor);
  viewMenu->AddItem(workspace);
  AddCommand(viewMenu, B_TRANSLATE("File board…"), kFileBoard);
  AddCommand(viewMenu, Listi::LinkPanelLabel(), Listi::kLinkPanelRoots);
  AddCommand(viewMenu, Listi::ReturnRootsLabel(), Listi::kReturnLinkedRoots);
  AddCommand(viewMenu, B_TRANSLATE("Compare folders..."), kCompareFolders);
  AddCommand(viewMenu, B_TRANSLATE("Inspect selected file pair…"), kInspectFilePair);
  AddCommand(viewMenu, B_TRANSLATE("Find duplicate files…"), Listi::kFindDuplicates);
  previewMenu = AddCommand(viewMenu, B_TRANSLATE("Inspector panel"), kPreviewToggle, 'P');
  inspectorDockItem = AddCommand(viewMenu, B_TRANSLATE("Detach Inspector"), Listi::kDetachInspector);
  quickViewMenu = AddCommand(viewMenu, B_TRANSLATE("Quick view"), kQuickView, 'P', B_SHIFT_KEY);
  AddCommand(viewMenu, B_TRANSLATE("Browse selection in Quick view…"), Listi::kBrowseSelection);
  treeToggle = AddCommand(viewMenu, B_TRANSLATE("Folder tree"), kToggleTree);
  viewMenu->AddSeparatorItem();
  fileView = new Listi::ShortcutMenu<BMenu>(B_TRANSLATE("Active pane view"));
  for (int32 i = 0; i < ViewModeCount; ++i) {
    auto choice = new BMessage(kGridMode);
    choice->AddInt32("mode", i);
    fileView->AddItem(new BMenuItem(ViewModeLabel(i), choice));
  }
  flatViewItem = AddCommand(fileView, ViewModeLabel(FlatMode), Listi::kFlatView);
  auto resetView = new BMessage(kGridMode);
  resetView->AddInt32("mode", -1);
  fileView->AddSeparatorItem();
  fileView->AddItem(new BMenuItem(B_TRANSLATE("Use workspace default"), resetView));
  viewMenu->AddItem(fileView);
  AddCommand(viewMenu, B_TRANSLATE("Play from this folder…"), Listi::kFolderPlay, 'J');
  AddCommand(viewMenu, B_TRANSLATE("Film…"), Listi::kFilmBrowser);
  AddCommand(viewMenu, B_TRANSLATE("Album panel"), Listi::kAlbumPanel);
  AddCommand(viewMenu, B_TRANSLATE("Audiobooks…"), Listi::kAudiobooksView);
  AddCommand(viewMenu, B_TRANSLATE("Podcasts…"), Listi::kPodcastsView);
  AddCommand(viewMenu, B_TRANSLATE("Music columns (Artist, Title, Album, Track)"), kMusicColumns)->SetEnabled(false);
  AddCommand(viewMenu, B_TRANSLATE("Mail columns (Sender, Subject, Date)"), kMailColumns)->SetEnabled(false);
  bankToggle = AddCommand(viewMenu, B_TRANSLATE("Show function buttons"), kToggleBank);
  fullBankToggle = AddCommand(viewMenu, B_TRANSLATE("Full action buttons"), kToggleFullBank);
  compactActions = new Listi::ShortcutMenu<BMenu>(B_TRANSLATE("Function actions"));
  viewMenu->AddItem(compactActions);
  AddItem(viewMenu);
}

void MainWindowMenu::SetTransferDirection(const char *direction, const char *estimate) {
  for (auto action : {kCopy, kMove}) {
    if (auto item = FindItem(action)) {
      BString label(action == kCopy ? B_TRANSLATE("Copy") : B_TRANSLATE("Move"));
      if (direction)
        label << ' ' << direction;
      else
        label << B_TRANSLATE(" to other panel");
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
    item->SetLabel(treeFocus ? B_TRANSLATE("Switch tree/list focus") : B_TRANSLATE("Switch panel"));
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
  inspectorDockItem->SetLabel(inspectorDetached ? B_TRANSLATE("Dock Inspector") : B_TRANSLATE("Detach Inspector"));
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
  SetHistoryItem(*undoFileItem, B_TRANSLATE("Undo file action"), undo, undoStep);
  SetHistoryItem(*redoFileItem, B_TRANSLATE("Redo file action"), redo, redoStep);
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
  AddCommand(compactActions, ActionText(action.description), action.message);
}
