// SPDX-License-Identifier: MIT
#include "FileListKeyMenuItem.h"
#include "BoardStatus.h"
#include "TextConvert.h"
#include "PathListPanel.h"
#include "FileContextMenu.h"
#include "FolderPlayer.h"
#include "Common.h"
#include "RecordingMatchWindow.h"
#include "CommandPalette.h"
#include "FolderHistory.h"
#include "MainWindow.h"
#include "CopyTextMenu.h"
#include "ShelfWindow.h"
#include <MenuItem.h>
#include <PopUpMenu.h>
#include <Screen.h>
#include <algorithm>
#include <Catalog.h>

#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "FileContextMenu"

namespace {
void FolderActions(BMenu &menu, const ContextMenuOptions &options) {
  auto add = [](BMenu &target, const char *label, uint32 what, bool enabled,
                int32 value = 0, bool marked = false) {
    auto message = new BMessage(what);
    message->AddBool("folderContext", true);
    message->AddInt32("value", value);
    auto item = new BMenuItem(label, message);
    item->SetEnabled(enabled);
    item->SetMarked(marked);
    target.AddItem(item);
  };
  if (options.history) {
    auto *history = new BMenu(B_TRANSLATE("Folder history"));
    add(*history, B_TRANSLATE("Open in window"), Listi::kFolderHistory, true);
    add(*history, B_TRANSLATE("Preview in other panel"), Listi::kPreviewHistory, options.dual);
    menu.AddItem(history);
  }
  add(menu, B_TRANSLATE("Find a command…"), Listi::kCommandPalette, true);
  add(menu, B_TRANSLATE("Detach to Single"), Listi::kTabDetach, true);
  const auto sort = options.sort;
  auto sorting = new BMenu(B_TRANSLATE("Sort by"));
  auto sortItem = [&](const char *label, int column, bool ascending,
                      bool marked) {
    auto message = new BMessage(kSort);
    message->AddBool("folderContext", true);
    message->AddInt32("value", column);
    message->AddBool("ascending", ascending);
    auto item = new BMenuItem(label, message);
    item->SetMarked(marked);
    sorting->AddItem(item);
  };
  const char *columns[] = {B_TRANSLATE("Name"), B_TRANSLATE("Size"), B_TRANSLATE("Modified")};
  for (int i = 0; i < 3; ++i)
    sortItem(columns[i], i, sort.ascending, sort.column == i);
  if (options.folderLocal && options.view == 0)
    add(*sorting, B_TRANSLATE("Calculate folder totals (bytes)"), kCalculateFolderTotals, true);
  sorting->AddSeparatorItem();
  sortItem(B_TRANSLATE("Ascending"), sort.column, true, sort.ascending);
  sortItem(B_TRANSLATE("Descending"), sort.column, false, !sort.ascending);
  menu.AddItem(sorting);
  auto views = new BMenu(B_TRANSLATE("View"));
  for (int32 mode = 0; mode < ViewModeCount; ++mode)
    add(*views, ViewModeLabel(mode), kGridMode, true, mode, options.view == mode);
  add(*views, ViewModeLabel(FlatMode), kGridMode, options.folderLocal, FlatMode);
  views->AddSeparatorItem();
  add(*views, B_TRANSLATE("Music columns (Artist, Title, Album, Track)"), kMusicColumns,
      options.musicColumnsAvailable, 0, options.musicColumnsShown);
  add(*views, B_TRANSLATE("Group by file type"), kGroupByType, options.view == 0 && options.folderLocal, 0, options.groupByType && options.view == 0);
  add(*views, B_TRANSLATE("Remember view for this folder"), kRememberView, true, 0,
      options.rememberView);
  add(*views, B_TRANSLATE("Use pane view for this folder"), kForgetView, options.rememberView);
  add(*views, B_TRANSLATE("Use workspace default"), kGridMode, true, -1);
  menu.AddItem(views);
  if (options.restoreSidebar)
    add(menu, B_TRANSLATE("Show sidebar"), kRestoreSidebar, true);
  const bool local = options.folderLocal;
  const bool writable = local || options.folderArchive;
  menu.AddSeparatorItem();
  add(menu, B_TRANSLATE("New file…"), kNewFile, local);
  add(menu, B_TRANSLATE("New folder..."), kMkdir, writable);
  add(menu, B_TRANSLATE("Paste here"), kClipboardPaste, writable);
  menu.AddSeparatorItem();
  add(menu, B_TRANSLATE("Refresh"), kRefresh, true);
  add(menu, B_TRANSLATE("Terminal here"), kTerminal, local);
  menu.AddSeparatorItem();
  add(menu, B_TRANSLATE("Properties..."), kProperties, local);
}
ContextAction Choose(BPopUpMenu &menu, BPoint screen) {
  auto chosen = menu.Go(screen, false, true, false);
  if (!chosen || !chosen->Message())
    return {};
  auto *root = dynamic_cast<Listi::ShortcutMenu<BPopUpMenu> *>(chosen->Menu());
  auto *submenu = dynamic_cast<Listi::ShortcutMenu<BMenu> *>(chosen->Menu());
  return {chosen->Message()->what,
          chosen->Message()->GetBool("folderContext", false),
          chosen->Message()->GetInt32("value", 0),
          chosen->Message()->GetBool("ascending", true), (root && root->MouseChoice()) || (submenu && submenu->MouseChoice())};
}
void FileActions(BMenu &menu, const ContextMenuOptions &options) {
  const bool single = options.selected == 1, directory = options.directory;
  const bool local = options.local, dual = options.dual;
  auto add = [&](const char *label, uint32 action, bool enabled = true) {
    auto message = new BMessage(action);
    if (action == kClipboardPaste)
      message->AddBool("folderContext", true);
    auto item = new BMenuItem(label, message);
    item->SetEnabled(enabled);
    menu.AddItem(item);
  };
  if (options.diskAction == Listi::kMountDisk) {
    add(B_TRANSLATE("Mount"), Listi::kMountDisk);
    add(B_TRANSLATE("Mount read-only"), Listi::kMountDiskReadOnly);
    return;
  }
  if (options.playbackSelection)
    add(B_TRANSLATE("Play"), Listi::kFolderPlay, Listi::PlaybackAvailable());
  add(B_TRANSLATE("Open"), kInvoke, single);
  if (options.musicSelection) {
    add(B_TRANSLATE("Recognize music…"), kRecognizeMusic);
    add(B_TRANSLATE("Find possible recording matches…"), Listi::kMatchRecordings, directory || options.selected > 1);
  }
  if (single && directory) {
    auto *openIn = new Listi::ShortcutMenu<BMenu>(B_TRANSLATE("Open in"));
    openIn->AddItem(new BMenuItem(B_TRANSLATE("New window"), new BMessage(kSelectedBrowser)));
    openIn->AddItem(new BMenuItem(B_TRANSLATE("New tab"), new BMessage(Listi::kTabNew)));
    menu.AddItem(openIn);
    if (options.diskAction == Listi::kUnmountDisk)
      add(B_TRANSLATE("Unmount"), Listi::kUnmountDisk);
    add(B_TRANSLATE("Detach to Single"), Listi::kTabDetach);
    add(B_TRANSLATE("Add to shortcuts…"), kAddShortcut, options.addShortcut);
  }
  if (!directory) {
    add(B_TRANSLATE("Open with..."), kOpenWith, single && local);
    add(options.singlePane ? "Preview beside file list" : "Preview in other panel",
        kPreviewOtherPanel, single);
    add(B_TRANSLATE("Preview in window"), kView, single);
    add(B_TRANSLATE("View as hex"), kHexView, single && local);
    if (options.canSetBoardStatus) {
      auto lanes = new BMenu(B_TRANSLATE("Set board status"));
      for (size_t i = 0; i < Listi::kBoardLanes.size(); ++i) {
        auto message = new BMessage(Listi::kSetBoardStatus);
        message->AddInt32("value", i);
        auto item = new BMenuItem(Listi::kBoardLanes[i], message);
        item->SetMarked(int(i) == options.boardLane);
        lanes->AddItem(item);
      }
      menu.AddItem(lanes);
    }
    // The existing conversion eligibility check already verifies regular local
    // entries in this folder against the identities frozen when the menu opened.
    if (single && options.convertText) {
      auto *formats = new BMenu(B_TRANSLATE("Import path list"));
      formats->AddItem(new BMenuItem(B_TRANSLATE("Line-separated paths…"), new BMessage(Listi::kImportLineList)));
      formats->AddItem(new BMenuItem(B_TRANSLATE("NUL-separated paths…"), new BMessage(Listi::kImportPathList)));
      menu.AddItem(formats);
    }
    if (options.convertText) {
      auto *formats = new BMenu(B_TRANSLATE("Convert text to new file"));
      for (int option = 0; const char *label = Listi::TextConversionLabel(option); ++option) {
        if (option == 4) formats->AddSeparatorItem();
        auto *message = new BMessage(Listi::kConvertText);
        message->AddInt32("value", option);
        formats->AddItem(new BMenuItem(label, message));
      }
      menu.AddItem(formats);
    }
    add(B_TRANSLATE("Edit"), kEdit, single && (local || options.archiveRemove));
    const std::string typeLabel =
        options.fileType.empty()
            ? "Select same file type"
            : "Select same file type (" + options.fileType + ")";
    add(typeLabel.c_str(), kSelectType, !options.fileType.empty());
  }
  menu.AddSeparatorItem();
  add(B_TRANSLATE("Copy"), kClipboardCopy, local || options.archiveRemove);
  add(B_TRANSLATE("Cut"), kClipboardCut, local || options.archiveRemove);
  AddCopyTextMenu(menu, local && options.selected, options.selected,
                  local && options.folderLocal && options.selected);
  add(B_TRANSLATE("Add to Shelf"), Listi::kAddToShelf, options.addToShelf);
  add(B_TRANSLATE("Paste here"), kClipboardPaste,
      options.folderLocal || options.folderArchive);
  add(B_TRANSLATE("Copy to other panel"), kCopy, dual);
  add(B_TRANSLATE("Move to other panel"), kMove, (local || options.archiveRemove) && dual);
  menu.AddSeparatorItem();
  if (single)
    add(B_TRANSLATE("Rename..."), kRename, local || options.archiveRemove);
  else
    add(B_TRANSLATE("Bulk rename..."), kBulkRename, local && options.folderLocal);
  add(B_TRANSLATE("Duplicate..."), kDuplicate, single && local);
  add(B_TRANSLATE("Create symbolic link..."), kCreateLink, single && local);
  if (local && options.folderLocal && !options.archiveRemove)
    menu.AddItem(new Listi::FileListKeyMenuItem("Move to Trash...", new BMessage(kDelete)));
  else
    add(options.archiveRemove ? "Delete from archive..." : "Move to Trash...",
        kDelete, local || options.archiveRemove);
  auto archives = new Listi::ShortcutMenu<BMenu>(B_TRANSLATE("Archives"));
  auto pack = new BMenuItem(B_TRANSLATE("Create archive..."), new BMessage(kCreateArchive));
  pack->SetEnabled(local);
  archives->AddItem(pack);
  auto extract =
      new BMenuItem(B_TRANSLATE("Extract to folder..."), new BMessage(kExtractArchive));
  extract->SetEnabled(!local || (single && !directory));
  archives->AddItem(extract);
  auto update =
      new BMenuItem(B_TRANSLATE("Add or replace files..."), new BMessage(kAddArchive));
  update->SetEnabled(options.archiveAdd);
  archives->AddItem(update);
  auto remove =
      new BMenuItem(B_TRANSLATE("Remove selected entries..."), new BMessage(kRemoveArchive));
  remove->SetEnabled(options.archiveRemove);
  archives->AddItem(remove);
  menu.AddItem(archives);
  menu.AddSeparatorItem();
  add(B_TRANSLATE("Properties..."), kProperties, single && local);
}
constexpr uint32 kSelectFiles = 'cfil', kSelectFolder = 'cfld';
void ContextSelector(BMenu &menu, bool folder, bool hasFiles) {
  auto files = new BMenuItem(B_TRANSLATE("Selected files"), new BMessage(kSelectFiles));
  files->SetMarked(!folder);
  files->SetEnabled(hasFiles);
  menu.AddItem(files);
  auto currentFolder =
      new BMenuItem(B_TRANSLATE("This folder"), new BMessage(kSelectFolder));
  currentFolder->SetMarked(folder);
  menu.AddItem(currentFolder);
  menu.AddSeparatorItem();
}
} // namespace
ContextAction ShowContextMenu(BPoint point, const ContextMenuOptions &options) {
  Listi::ShortcutMenu<BPopUpMenu> files("File actions", false, false),
      folder("Folder actions", false, false);
  ContextSelector(files, false, options.selected != 0);
  ContextSelector(folder, true, options.selected != 0);
  FileActions(files, options);
  FolderActions(folder, options);
  // Reserve an anchor that fits either menu. Switching context near an edge
  // must not move the selector under the pointer or lose the original owner.
  float fileWidth, fileHeight, folderWidth, folderHeight;
  files.GetPreferredSize(&fileWidth, &fileHeight);
  folder.GetPreferredSize(&folderWidth, &folderHeight);
  const BRect bounds = BScreen().Frame().InsetByCopy(8, 8);
  const float width =
      options.selected ? std::max(fileWidth, folderWidth) : folderWidth;
  const float height =
      options.selected ? std::max(fileHeight, folderHeight) : folderHeight;
  point.x = std::max(bounds.left, std::min(point.x, bounds.right - width));
  point.y = std::max(bounds.top, std::min(point.y, bounds.bottom - height));
  bool showingFolder = options.folder || !options.selected;
  for (;;) {
    const auto choice = Choose(showingFolder ? folder : files, point);
    if (choice.what == kSelectFiles && options.selected)
      showingFolder = false;
    else if (choice.what == kSelectFolder)
      showingFolder = true;
    else
      return choice;
  }
}
