// SPDX-License-Identifier: MIT
#include "PluginLoader.h"
#include "BoardStatus.h"
#include "TextConvert.h"
#include "PathListPanel.h"
#include "FileRevisionKey.h"
#include "ShortcutHintInput.h"
#include "PaneContextMenu.h"
#include "FileClipboard.h"
#include "FileContextMenu.h"
#include "FolderPlayer.h"
#include "JobSnapshot.h"
#include "MainWindow.h"
#include "MusicTags.h"
#include "MusicRecognitionWindow.h"
#include "RecordingMatchWindow.h"
#include "Pane.h"
#include "PropertiesWindow.h"
#include "FileProperties.h"
#include <fs_info.h>
#include <unistd.h>
#include <cstring>
#include "SavedPlaces.h"
#include "Shelf.h"
#include "ShelfWindow.h"
#include "VirtualFile.h"
#include <algorithm>
#include <exception>
#include <stdexcept>
#include <sys/stat.h>
#include <utility>
#include <Catalog.h>

#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "PaneContextMenu"


namespace Listi {

PaneContextMenuResult RunPaneContextMenu(
    const BMessage &request, Pane &pane, Pane &other, int owner,
    bool singlePane, bool dual, bool rememberView,
    const SavedPlaces &places, bool placesWritable) {
  const auto selected = pane.Selected();
  const std::string folder = pane.Path(), destination = other.Path();
  const bool background = request.GetBool("folderContext", false);
  const auto *disk = pane.SelectedDisk();
  const uint32 diskAction = disk && disk->partition
      ? (disk->unmountedDisk ? kMountDisk : kUnmountDisk) : 0;
  const DiskPartition partition = diskAction ? *disk->partition : DiskPartition{};
  const auto revision = pane.SelectionRevision();
  if (!background && selected.empty() && !diskAction)
    return {};
  const bool folderLocal = !pane.IsSearchList() && folder != "@disks" && !Listi::IsVirtual(folder);
  bool local = true;
  for (const auto &path : selected)
    local &= !Listi::IsVirtual(path);
  BMessage snapshot;
  std::map<std::string, NodeIdentity> rowNodes;
  std::exception_ptr fileSnapshotError;
  Listi::Job shelfSnapshot{Listi::Action::Copy, selected, ""};
  bool canAddToShelf = false;
  if (!selected.empty() && local) {
    try {
      rowNodes = pane.SelectedLocalIdentities(kFileSelectionLimit);
      snapshot = Listi::MakeFileSelection(selected, false, rowNodes);
    } catch (...) {
      fileSnapshotError = std::current_exception();
    }
    // Shelf accepts overlapping folders and distinct hard-link names;
    // the native transfer clipboard has stricter rules for those.
    if (folder != "@disks" &&
        selected.size() <= Listi::Shelf::kMaximumEntries) {
      try {
        shelfSnapshot.expectedSources = pane.SelectedLocalIdentities();
        FreezeLocalJob(shelfSnapshot);
        canAddToShelf = true;
      } catch (const std::runtime_error &) {
        // An unavailable selection cannot be saved to the Shelf.
      }
    }
  }
  struct stat folderBefore {};
  if (folderLocal && (stat(folder.c_str(), &folderBefore) ||
                      !S_ISDIR(folderBefore.st_mode)))
    throw std::runtime_error(
        "The folder is unavailable. Open the menu again.");
  struct stat before {};
  const bool destinationKnown = !stat(destination.c_str(), &before);
  BPoint screen;
  if (request.FindPoint("screen", &screen) != B_OK)
    return {};
  ContextMenuOptions options;
  options.folder = background;
  options.selected = diskAction == kMountDisk ? 1 : selected.size();
  options.diskAction = diskAction;
  options.directory = request.GetBool("directory", false);
  options.local = local;
  options.dual = dual && !other.IsSearchList();
  options.folderLocal = folderLocal;
  options.history = folderLocal && pane.HasHistoryHint();
  const auto folderLocation = Listi::ParseLocation(folder);
  options.folderArchive = folderLocation.Archive();
  options.archiveAdd =
      folderLocation.Archive() ||
      (selected.size() == 1 && local && !options.directory);
  options.archiveRemove = !selected.empty();
  std::string selectedArchive;
  for (const auto &path : selected) {
    auto selectedLocation = Listi::ParseLocation(path);
    if (!selectedLocation.Archive() ||
        (!selectedArchive.empty() &&
         selectedArchive != selectedLocation.archive)) {
      options.archiveRemove = false;
      break;
    }
    selectedArchive = selectedLocation.archive;
  }
  const auto musicScan = pane.ColumnPresetRevision(kMusicColumns);
  options.musicColumnsAvailable = musicScan >= 0;
  options.musicColumnsShown = pane.ActiveColumnPreset() == kMusicColumns;
  options.playbackSelection = !background && folderLocal && local && !disk && !options.directory &&
      revision >= 0 && selected.size() == 1 && IsPlaybackName(selected.front());
  options.musicSelection = MediaPlugin() && folderLocal && local && !disk && !selected.empty() &&
      ((selected.size() == 1 && options.directory) ||
       std::all_of(selected.begin(), selected.end(), IsMusicFilename));
  options.fileType = pane.SelectedFileType();
  options.groupByType = pane.GroupedByType();
  options.sort = pane.Sorting();
  options.view = pane.CurrentView();
  options.singlePane = singlePane;
  options.rememberView = rememberView;
  options.addToShelf = canAddToShelf;
  options.restoreSidebar = pane.SidebarCanBeRestored();
  options.addShortcut =
      options.directory && selected.size() == 1 && placesWritable &&
      !places.Find(selected.front()) &&
      places.Items().size() < Listi::SavedPlaces::Limit;
  std::optional<PropertySession> boardFile;
  std::optional<FileAttribute> oldStatus;
  if (!background && options.view == 0 && folderLocal && local && selected.size() == 1 &&
      revision >= 0 && !options.directory) {
    const auto ids = pane.SelectedLocalIdentities();
    const auto found = ids.find(selected.front());
    struct stat file;
    fs_info volume;
    if (found != ids.end() && !lstat(selected.front().c_str(), &file) &&
        S_ISREG(file.st_mode) && (file.st_mode & 0222) && file.st_dev == folderBefore.st_dev &&
        !fs_stat_dev(file.st_dev, &volume) && !strcmp(volume.fsh_name, "bfs") &&
        !(volume.flags & (B_FS_IS_READONLY | B_FS_IS_SHARED)) &&
        !access(selected.front().c_str(), W_OK)) {
      try {
        boardFile.emplace(selected.front());
        oldStatus = boardFile->Inspect(kBoardStatus, found->second.device, found->second.inode);
        if (oldStatus && oldStatus->editable && oldStatus->type == B_STRING_TYPE)
          options.boardLane = NamedBoardLane(oldStatus->text);
        options.canSetBoardStatus = !oldStatus || options.boardLane >= 0;
      } catch (const std::runtime_error &) {
        boardFile.reset();
      }
    }
  }
  Job textJob{Action::ConvertText, {}, folder};
  if (!background && folderLocal && local && !disk && !options.directory && revision >= 0) {
    textJob.expectedSources = std::move(rowNodes);
    for (const auto &path : selected) {
      const auto expected = textJob.expectedSources.find(path);
      struct stat current;
      // Flat and search views can contain rows from unrelated folders.
      if (Join(folder, Leaf(path)) != path || expected == textJob.expectedSources.end() ||
          lstat(path.c_str(), &current) || !S_ISREG(current.st_mode) ||
          current.st_dev != expected->second.device || current.st_ino != expected->second.inode)
        break;
      textJob.textRevisions.emplace(path, FileRevisionKey(current));
    }
    options.convertText = !selected.empty() && textJob.textRevisions.size() == selected.size();
    textJob.expectedDestination = {int32_t(folderBefore.st_dev), int64_t(folderBefore.st_ino)};
  }
  const auto choice = ShowContextMenu(screen, options);
  const uint32 action = choice.what;
  if (!action)
    return {};
  if (!pane.IsSource() || selected != pane.Selected() ||
      folder != pane.Path() || destination != other.Path())
    throw std::runtime_error(
        "The panel changed. Open the file menu again.");
  if (action == kFolderPlay && (!options.playbackSelection || revision != pane.SelectionRevision()))
    throw std::runtime_error("The playback selection changed. Open the menu again.");
  if (action == kImportLineList || action == kImportPathList) {
    if (!options.convertText || selected.size() != 1 || revision != pane.SelectionRevision())
      throw std::runtime_error("The selection changed. Open the file menu again.");
    const auto &file = selected.front();
    struct stat current;
    if (lstat(file.c_str(), &current) || FileRevisionKey(current) != textJob.textRevisions.at(file))
      throw std::runtime_error("The selected path list changed. Open the file menu again.");
    return {BMessage(action), {}};
  }
  if (action == kConvertText) {
    if (!options.convertText || revision != pane.SelectionRevision() || !TextConversionLabel(choice.value))
      throw std::runtime_error("The text selection changed. Open the file menu again.");
    textJob.sources = selected;
    textJob.textOption = choice.value;
    return {BMessage(action), {}, std::move(textJob)};
  }
  if (action == kSetBoardStatus) {
    if (!boardFile || !options.canSetBoardStatus || choice.value < 0 ||
        size_t(choice.value) >= kBoardLanes.size() || revision != pane.SelectionRevision() ||
        pane.CurrentView() != 0)
      throw std::runtime_error("The status selection changed. Open the menu again.");
    if (choice.value != options.boardLane) {
      boardFile->Save(oldStatus ? &*oldStatus : nullptr, kBoardStatus,
                      B_STRING_TYPE, kBoardLanes[choice.value]);
      pane.Reload();
    }
    return {};
  }
  const bool mount = action == kMountDisk || action == kMountDiskReadOnly;
  if (mount || action == kUnmountDisk) {
    const auto *current = pane.SelectedDisk();
    if (revision < 0 || revision != pane.SelectionRevision() || !current ||
        !current->partition || !(*current->partition == partition) ||
        diskAction != (mount ? kMountDisk : kUnmountDisk))
      throw std::runtime_error("The disk selection changed. Open the menu again.");
    pane.ChangeDiskMount(*current, action);
    return {};
  }
  if (action == kTabDetach) {
    BMessage detach(kTabDetach);
    detach.AddInt32("pane", owner);
    return {detach, {}};
  }
  // Browsing a directory (including a volume root) needs no transfer identity.
  if (action == kSelectedBrowser || action == kTabNew) {
    if (!options.directory || selected.size() != 1 || pane.SelectedFolder() != selected.front())
      throw std::runtime_error("The selected folder changed. Open the menu again.");
    BMessage command(action);
    if (command.AddInt32("pane", owner) != B_OK ||
        command.AddString("contextFolder", selected.front().c_str()) != B_OK)
      throw std::runtime_error("Could not open the selected folder.");
    return {command, {}};
  }
  if (action == kCopyPaths || action == kCopyNames || action == kCopyRelative) {
    CopySelectionText(action, selected, folder);
    pane.ShowStatus(B_TRANSLATE("Selection copied as text."));
    return {};
  }
  if (action == kRestoreSidebar) {
    BMessage restore(kRestoreSidebar);
    pane.MessageReceived(&restore);
    return {};
  }
  if (action == kAddShortcut) {
    if (!options.addShortcut)
      return {};
    // A shortcut stores an address, not a clipboard reference. Volume
    // roots and other browsable folders need no clipboard eligibility.
    struct stat shortcut {};
    if (local && (stat(selected.front().c_str(), &shortcut) ||
                  !S_ISDIR(shortcut.st_mode)))
      throw std::runtime_error("The selected folder is unavailable.");
    BMessage command(kPlaceAction);
    command.AddInt32("action", 0);
    command.AddString("path", selected.front().c_str());
    command.AddInt32("pane", owner);
    return {command, {}};
  }
  BMessage command(action);
  if (choice.mouseChoice) command.AddBool(kMouseCommand, true);
  if (action == Listi::kAddToShelf) {
    if (options.addToShelf)
      return {command, std::move(shelfSnapshot.expectedSources)};
    return {};
  }
  if (choice.folder) {
    struct stat folderAfter {};
    if (folderLocal && (stat(folder.c_str(), &folderAfter) ||
                        folderBefore.st_dev != folderAfter.st_dev ||
                        folderBefore.st_ino != folderAfter.st_ino))
      throw std::runtime_error(
          "The folder changed. Open the menu again.");
    if (action == kMusicColumns && options.musicColumnsAvailable) {
      BMessage command(kMusicColumns);
      command.AddInt32("pane", owner);
      command.AddInt64("scan", musicScan);
      pane.MessageReceived(&command);
      return {};
    }
    if (action == kCalculateFolderTotals && folderLocal && options.view == 0) {
      pane.CalculateFolderTotals(folderAfter);
      return {};
    }
    if (action == kSort) {
      pane.Sort({choice.value, choice.ascending});
      pane.RememberChangedSort();
      return {};
    }
    if (action == kGroupByType || action == kGridMode || action == kRememberView ||
        action == kForgetView) {
      BMessage command(action);
      if (action == kGridMode)
        command.AddInt32("mode", choice.value);
      pane.MessageReceived(&command);
      return {};
    }
    if (action == kProperties) {
      OpenFileProperties(folder, BMessenger(&pane));
      return {};
    }
    if (action == kRefresh)
      return {command, {}};
  } else if ((action == kRecognizeMusic || action == kMatchRecordings) && options.musicSelection) {
    if (!MediaPlugin()) return {};
    // A read-only lookup is not a transfer; distinct hard-link names are valid.
    if (selected.size() > 256)
      throw std::runtime_error("Select one album folder or up to 256 tracks.");
    if (revision < 0 || pane.SelectionRevision() != revision)
      throw std::runtime_error("The music selection changed. Open the menu again.");
    const auto musicNodes = pane.SelectedLocalIdentities(256);
    for (const auto& path : selected) {
      const auto found = musicNodes.find(path);
      struct stat current;
      if (found == musicNodes.end() || lstat(path.c_str(), &current) ||
          current.st_dev != found->second.device || current.st_ino != found->second.inode ||
          !(S_ISREG(current.st_mode) || (selected.size() == 1 && S_ISDIR(current.st_mode))))
        throw std::runtime_error("The music selection changed. Select local tracks or an album folder again.");
    }
    if (action == kMatchRecordings)
      OpenRecordingMatchWindow(selected);
    else
      OpenMusicRecognitionWindow(BMessenger(&pane), selected);
    return {};
  } else if (local) {
    if (fileSnapshotError)
      std::rethrow_exception(fileSnapshotError);
    Listi::ReadFileClipboard(snapshot);
  }
  if (action == kCopy || action == kMove || action == kCreateLink) {
    struct stat after {};
    if (destinationKnown &&
        (stat(destination.c_str(), &after) ||
         before.st_dev != after.st_dev || before.st_ino != after.st_ino))
      throw std::runtime_error(
          "The destination changed. Open the file menu again.");
  }
  if (action != kInvoke)
    return {command, {}};
  pane.MessageReceived(&command);
  return {};
}

} // namespace Listi
