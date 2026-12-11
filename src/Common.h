// SPDX-License-Identifier: MIT
#pragma once
#include "WorkspaceLayout.h"
#include "PaneSort.h"
#include <Catalog.h>
#include <optional>
#include <Font.h>
#include <InterfaceDefs.h>
#include <Message.h>
#include <Messenger.h>
#include <String.h>
#include <atomic>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>
// Stable installed-app identity; not a display name.
constexpr const char *kSignature = "application/x-vnd.Listi";
enum : uint32 {
  kGridMode = 'gmod',
  kMusicColumns = 'mcol', kMailColumns = 'emcl',
  kRecognizeMusic = 'mrcg', kMusicRecognitionApplied = 'mrap',
  kGroupByType = 'grty',
  kRememberView = 'grem',
  kForgetView = 'gfor',
  kSaveFolderLayout = 'nfsv', kFolderLayoutNamed = 'nfnm', kApplyFolderLayout = 'nfap',
  kSort = 'sort',
  kCalculateFolderTotals = 'cftb',
  kFolderTotalsReady = 'rftr',
  kWorkspace = 'wksp',
  kContextMenu = 'ctxm',
  kActivate = 'actv',
  kNavigate = 'navi',
  kBack = 'back',
  kForward = 'frwd',
  kPlaceAction = 'plac',
  kAddShortcut = 'padd',
  kRestoreSidebar = 'sbrs',
  kPlaceAccepted = 'pacc',
  kSavePlaces = 'psav',
  kPlacesSaved = 'psvd',
  kScan = 'scan',
  kRows = 'rows',
  kScanDone = 'done',
  kInvoke = 'invo',
  kSelection = 'sels',
  kPreviewSelection = 'pvsl',
  kPreviewToggle = 'pvtg',
  kPreviewOtherPanel = 'pvop',
  kCloseQuickView = 'qvcl',
  kPaneDisplay = 'pnds',
  kParent = 'prnt',
  kRoot = 'root',
  kHome = 'home',
  kDesktop = 'desk',
  kDisks = 'disk',
  kProperties = 'prop',
  kFileTypeIcon = 'ftic',
  kFilePanelFavorite = 'fpfa',
  kFilePanelFavoriteNamed = 'fpfn',
  kOpenWith = 'opwi',
  kClipboardCopy = 'ccpy',
  kExportFileList = 'exfl',
  kCreateChecksumManifest = 'shcr', kVerifyChecksumManifest = 'shvf',
  kCreateSfvManifest = 'sfcr', kVerifySfvManifest = 'sfvf',
  kSplitFile = 'flsp', kCombineParts = 'fljp',
  kCopyPaths = 'cpat',
  kAboutListi = 'abli',
  kCopyNames = 'cpnm',
  kCopyRelative = 'cpre',
  kClipboardCut = 'ccut',
  kClipboardPaste = 'cpst',
  kClipboardSaveText = 'ctsf',
  kClipboardSaveImage = 'cpsg',
  kDuplicate = 'dupl',
  kCreateLink = 'link',
  kCreateArchive = 'arcr',
  kExtractArchive = 'arex',
  kAddArchive = 'arad',
  kRemoveArchive = 'arrm',
  kCopyToWindow = 'cpwi',
  kCheckCopy = 'ckcp',
  kReviewBeforeMove = 'rvbm',
  kPhotoCalendar = 'phcl',
  kPhotoCalendarRecursive = 'phcr',
  kCopy = 'copy',
  kDeferCopy = 'dfcp',
  kMove = 'move',
  kDelete = 'dele',
  kPermanentDelete = 'pdel',
  kRestore = 'rest',
  kTrashFolder = 'trsh',
  kPreviewProjectTemplate = 'ftpv',
  kMkdir = 'mkdr',
  kNewFile = 'nefl',
  kRename = 'rnam',
  kBulkRename = 'brnm', kCorrectBulkRename = 'brcr',
  kBulkRenameAccepted = 'brac',
  kUndoBulkRename = 'ubrn',
  kUndoFileAction = 'fuNd',
  kRedoFileAction = 'frDo',
  kView = 'view',
  kHexView = 'hxvw',
  kEdit = 'edit',
  kAll = 'sall',
  kSelectType = 'styp',
  kSelectDngFamily = 'sdng',
  kRestorePreviousSelection = 'rpsl',
  kSelectPattern = 'spat',
  kSelectFilter = 'sflt',
  kCompareFolders = 'fcmp',
  kInspectFilePair = 'ifpr',
  kFileBoard = 'fbrd',
  kNone = 'snon',
  kInvert = 'sinv',
  kSwap = 'swap',
  kSame = 'same',
  kRefresh = 'rfsh',
  kOfflineCatalog = 'ofcw',
  kSearch = 'srch',
  kFindSimilar = 'fsim',
  kRevealSearch = 'srev',
  kFilter = 'fltr',
  kFilterChanged = 'flch',
  kClearFilter = 'flcl',
  kInlineCancel = 'ican',
  kFilterDone = 'fldn',
  kTerminal = 'term',
  kPreferences = 'pref',
  kSharedPreferences = 'shpf',
  kApplyPreferences = 'aprf',
  kCommand = 'cmdl',
  kDrop = 'drop',
  kSwitch = 'swch',
  kJobUpdate = 'jupd',
  kFileProgress = 'fprg',
  kFileErrorSelected = 'ferr',
  kJobDone = 'jdon',
  kQueueWake = 'qwke',
  kVolumeUnavailable = 'vuna',
  kOperationErrorDismissed = 'oeam',
  kPause = 'paus',
  kAbort = 'abor',
  kConflict = 'conf',
  kAnswer = 'answ',
  kPeekFolder = 'pkfl',
  kShowJobs = 'jobs',
  kReviewSavedJobs = 'jrvw',
  kReviewRecovery = 'rvrc',
  kNameAccepted = 'name',
  kOpenPaths = 'opth'
};
struct FolderView {
  int32 mode = 0;
  // A custom primary key is identified by its BFS name, never a pane-local slot.
  std::optional<PaneSort> sorting;
  std::string sortAttribute;
  // Absent in older records: inherit the panel columns. Empty: show none.
  std::optional<std::vector<std::string>> columns;
  bool groupByType = false;
  void LoadDetails(const BMessage &);
  void StoreDetails(BMessage &) const;
};
using FolderViews = std::map<std::string, FolderView>;

struct Preferences : WorkspaceLayout {
  BFont font = *be_plain_font;
  enum FolderOpening : int32 { NewWindow, NewTab, Ask };
  inline static constexpr const char *FolderOpeningLabels[] = {
      B_TRANSLATE_MARK_CONTEXT("Independent window", "FolderOpening"),
      B_TRANSLATE_MARK_CONTEXT("Folder tab", "FolderOpening"),
      B_TRANSLATE_MARK_CONTEXT("Ask each time", "FolderOpening")};
  static const char *FolderOpeningText(const char *label) {
    return B_TRANSLATE_NOCOLLECT_CONTEXT(label, "FolderOpening");
  }
  FolderOpening folderOpening = NewWindow;
  bool separateWindows = true;
  bool embeddedPlayback = true;
  bool operationsInWindow = false, copyCompletionSound = false;
  bool popupFeedback = false;
  std::map<uint32, bool> menuPlacement; // Only overrides, keyed by stable command message.
  bool showMediaFolderHints = true;
  static std::string MediaHintKey(const std::string &path, int64 node);
  bool MediaHintDismissed(const std::string &path, int64 node) const;
  std::set<std::string> dismissedMediaHints;
  bool shortcutHints = false;
  bool icons = true, size = true, date = true, alwaysFolderTabs = false;
  struct RenameBinding {
    const char *label;
    char key;
    uint32 modifiers;
  };
  // Stored by index. Keep the default first and append any new choices.
  inline static constexpr RenameBinding RenameBindings[] = {
      {"Command+R (default)", 'R', B_COMMAND_KEY},
      {"Command+Shift+R", 'R', B_COMMAND_KEY | B_SHIFT_KEY},
      {"Command+Shift+M", 'M', B_COMMAND_KEY | B_SHIFT_KEY},
      {"Command+Shift+G", 'G', B_COMMAND_KEY | B_SHIFT_KEY},
      {"Command+Shift+H", 'H', B_COMMAND_KEY | B_SHIFT_KEY},
      {"Command+Shift+J", 'J', B_COMMAND_KEY | B_SHIFT_KEY},
      {"Command+Shift+U", 'U', B_COMMAND_KEY | B_SHIFT_KEY},
      {"Command+Shift+W", 'W', B_COMMAND_KEY | B_SHIFT_KEY}};
  uint8 renameBinding = 0;
  // Quick overrides are independent of saved layout profiles.
  int32 tviskiptButtons = -1, smidjaButtons = -1;
  bool ActionButtonsVisible() const {
    int32 choice = IsSmidja() ? smidjaButtons : tviskiptButtons;
    return SinglePane() || choice < 0 ? buttons : choice == 1;
  }
  bool CanToggleFullActionButtons() const {
    return !toolbars.customized && !SinglePane() && ActionButtonsVisible() && !actionButtons.empty();
  }
  BMessage selectionAction; // Private launcher configuration, never imported from working sets.
  WorkspaceProfiles profiles;
  WorkspaceLayout CaptureLayout() const { return *this; }
  void ApplyLayout(const WorkspaceLayout &layout) {
    static_cast<WorkspaceLayout &>(*this) = layout;
  }
  void ResetLayout() { ApplyLayout(WorkspaceLayout{}); }
  FolderViews folderViews, namedFolderLayouts;
  BString editor = "/boot/system/apps/StyledEdit",
          terminal = "/boot/system/apps/Terminal";
  BString folders = "system", files = "system", links = "system";
  rgb_color Color(const BString &value) const;
  void Load(const BMessage &);
  BMessage SharedChanges(const Preferences *before = nullptr) const;
  void ApplyShared(const BMessage &);
  void ApplyDialog(const BMessage &);
  BMessage Save() const;
};
bool PreferencesOpenFor(BMessenger owner);
void OpenPreferences(BMessenger target, const Preferences &);
