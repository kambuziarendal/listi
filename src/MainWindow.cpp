// SPDX-License-Identifier: MIT
#include "PluginLoader.h"
#include <stdexcept>
#include <cctype>
#include <map>
#include "UnavailableVolume.h"
#include "CopyTiming.h"
#include "../build/ListiBuildIdentity.h"
#include "FileClipboard.h"
#include <Alert.h>
#include <FilePanel.h>
#include <Invoker.h>
#include <sys/utsname.h>
#include <sys/stat.h>
#include <cstdlib>
#include "MainWindow.h"
#include "LinkedPanels.h"
#include "PhotoCalendar.h"
#include "MediaFolderKindWindow.h"
#include "MediaOrganizer.h"
#include "SubtitleDownloadWindow.h"
#include "SelectionQuickView.h"
#include <DiskDeviceRoster.h>
#include "GitHubAccount.h"
#include "GitHubEpoch.h"
#include "WindowOverview.h"
#include "FolderTabs.h"
#include <Screen.h>
#include <NodeMonitor.h>
#include "WorkingSets.h"
#include "CommandPalette.h"
#include "OpenWith.h"
#include "SelectionLibrary.h"
#include "StoredFields.h"
#include <atomic>
#include <MenuItem.h>
#include <PopUpMenu.h>
#include "LayoutIntroduction.h"
#include "OfflineGuide.h"
#include "AlbumWindow.h"
#include "SpokenCommands.h"
#include "FolderPlayer.h"
#include "FilmBrowser.h"
#include "SpokenWindow.h"
#include "FolderHistory.h"
#include "FileBoardWindow.h"
#include "AutomaticHistory.h"
#include "HistorySettings.h"
#include "HistoryPaneHint.h"
#include "FileListExportWindow.h"
#include "ChecksumManifestWindow.h"
#include "AttributePreviewWindow.h"
#include "RecoveryReviewWindow.h"
#include "FlatView.h"
#include "QuickNameWindow.h"
#include "MainWindowMenu.h"
#include "DuplicateReview.h"
#include "ApplicationServices.h"
#include "ArchivePasswords.h"
#include "Common.h"
#include "ClipboardFlow.h"
#include "FileDropFlow.h"
#include "FileOperationFlow.h"
#include "PaneContextMenu.h"
#include "ArchiveEditor.h"
#include "FolderCompare.h"
#include "SelectedFileInspectionWindow.h"
#include "PropertiesWindow.h"
#include "OpenWith.h"
#include "SavedNavigationController.h"
#include "FilePanelFavorite.h"
#include <FindDirectory.h>
#include <Path.h>
#include "SearchWindow.h"
#include "OfflineCatalog.h"
#include "PathListPanel.h"
#include "ClipboardLock.h"
#include "ShelfController.h"
#include "ShelfWindow.h"
#include "ShelfCollections.h"
#include "ImagePreview.h"
#include "InspectorEditor.h"
#include "InlineAction.h"
#include "OperationQueue.h"
#include "Pane.h"
#include "PaneSidebar.h"
#include "PanelTools.h"
#include "ShelfCollectionTab.h"
#include "TerminalDock.h"
#include "ViewVisibility.h"
#include "VirtualFile.h"
#include "WindowKeyFilter.h"
#include "ShortcutHintInput.h"
#include "FolderPeek.h"
#include "WindowScripting.h"
#include "WorkspaceEditor.h"
#include "WorkspaceSplit.h"
#include "WorkspaceToolbar.h"
#include "WrappedLabel.h"
#include <Application.h>
#include <array>
#include <exception>
#include <GroupView.h>
#include <LayoutBuilder.h>
#include <SplitView.h>
#include <Window.h>
#include <cstring>
#include <memory>
#include <utility>
#include <Catalog.h>

#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "MainWindow"

using Listi::PanelPage;

void PostMainWindowNotice(const char *text) {
  if (auto *window = dynamic_cast<BWindow *>(BLooper::LooperForThread(find_thread(nullptr)))) {
    if (window->FindView("first panel tools")) {
      BMessage local(kInlineNotice);
      local.AddString("error", text);
      window->PostMessage(&local);
      return;
    }
  }
  BMessage error(kServiceError);
  error.AddString("error", text);
  be_app->PostMessage(&error);
}

void ShowQuitBlocker(const char *text) {
  auto *alert = new BAlert("Cannot close Listi", text, B_TRANSLATE("OK"), nullptr, nullptr,
                           B_WIDTH_AS_USUAL, B_WARNING_ALERT);
  alert->SetShortcut(0, B_ESCAPE);
  alert->Go(nullptr);
}

namespace {
class CloseAlert : public BAlert {
public:
  CloseAlert(BMessenger recipient, BMessage *message, const char *title,
             const char *description, const char *action)
      : BAlert(title, description, B_TRANSLATE("Cancel"), action, nullptr,
               B_WIDTH_AS_USUAL, B_WARNING_ALERT), result(message, recipient) {
    SetShortcut(0, B_ESCAPE);
    SetDefaultButton(ButtonAt(0));
  }

  void ShowPrompt() { Go(&result); }

private:
  BInvoker result; // BAlert borrows the invoker until the dialog closes.
};
} // namespace

BMessenger ConfirmClosingCLIs(BMessenger recipient, uint32 command, bool wholeApp) {
  auto *alert = new CloseAlert(recipient, new BMessage(command), B_TRANSLATE("Close CLI sessions?"),
      wholeApp
          ? B_TRANSLATE("Listi has open CLI sessions. Closing them stops their shells and may interrupt running commands.")
          : B_TRANSLATE("This window has open CLI sessions. Closing them stops their shells and may interrupt running commands."),
      wholeApp ? B_TRANSLATE("Close CLI and quit") : B_TRANSLATE("Close CLI and window"));
  BMessenger target(alert);
  alert->ShowPrompt();
  return target;
}

bool CheckSharedQuitBlockers() {
  if (Listi::FolderHistoryBusy())
    ShowQuitBlocker(B_TRANSLATE("A folder history operation is running. Let it finish or cancel it, then try again."));
  else if (Listi::SearchAttributeWriteBusy())
    ShowQuitBlocker(B_TRANSLATE("Search attributes are being applied. Let the batch finish before quitting."));
  else if (Listi::ChecksumManifestBusy())
    ShowQuitBlocker(B_TRANSLATE("A checksum operation is running. Finish or cancel it before quitting."));
  else if (Listi::DuplicateReviewBusy())
    ShowQuitBlocker(B_TRANSLATE("A duplicate scan is running. Cancel it or wait for it to finish."));
  else if (FolderCompareBusy())
    ShowQuitBlocker(B_TRANSLATE("A folder comparison is running. Let it finish or cancel it, then try again."));
  else if (!InspectorEditorsAllowQuit())
    ShowQuitBlocker(B_TRANSLATE("An editor is still open with unsaved changes or is busy. Check the editor before closing Listi."));
  else if (!FilePropertiesAllowQuit())
    ShowQuitBlocker(B_TRANSLATE("File Properties has unsaved changes or is busy. Check that window before closing Listi."));
  else if (!OpenWithAllowQuit())
    ShowQuitBlocker(B_TRANSLATE("Open With is still working. Let it finish before closing Listi."));
  else if (!ArchiveEditorsAllowQuit())
    ShowQuitBlocker(B_TRANSLATE("An archive editor is still working. Let it finish before closing Listi."));
  else
    return true;
  return false;
}

namespace {
constexpr uint32 kConfirmWindowCLIQuit = 'wccl', kConfirmBackgroundCopy = 'wcbc';
std::atomic<int> browserCount{0};
class MainWindow : public Listi::WorkingWindow {
  BMessenger overview, decisions, liveJobs, guide;
  uint64_t observedGitHubEpoch = Listi::gitHubEpoch.load();
  uint64_t observedFtpChanges = Listi::ftpSnapshotChanges.load();
  uint64_t observedGitHubChanges = Listi::GitHubObservations::changes.load();
  uint64_t observedGitHubPurge = Listi::GitHubObservations::privatePurge.load();
  std::vector<BMessage> historyPairs;
  bool readingConfig = false, refreshConfig = false, automaticEnabled = false;
  std::string titleLocation;
  std::string detachedWorkNotice;
  std::array<std::string, 2> tabLocations, probedFolders;
  bool sessionLayout = false;
  std::optional<bool> wasEinn;
  BRect wideFrame, einnFrame;
  BrowserOpener openBrowser;
  Preferences prefs;
  BMessenger service;
  BMessenger searchWindow, recentlyModifiedWindow, quickNameWindow;
  Listi::SavedNavigationController savedNavigation;
  std::array<Pane *, 2> panes{};
  Listi::ShelfController shelf{BMessenger(this), panes};
  MainWindowMenu *menu = new MainWindowMenu(prefs.menuPlacement);
  int menuTrackingDepth = 0;
  bool menuPlacementPending = false;
  Listi::WorkspaceToolbar toolbar{*this, *menu, prefs};
  Listi::WorkspaceSplit *split;
  Listi::LinkedPanels *linked = new Listi::LinkedPanels();
  OperationQueue queue{BMessenger(this)};
  InlineAction *actionArea = new InlineAction(BMessenger(this),
                                             [this] { toolbar.Refresh(true); });
  BGroupView *folderPlayer = Listi::CreateFolderPlayer();
  WrappedLabel *shortcutHint = new WrappedLabel("shortcut hint", "");
  bigtime_t shortcutHintUntil = 0;
  int64 openRequest = 0;
  Listi::ClipboardFlow clipboard{*actionArea, queue};
  Listi::FileDropFlow fileDrop{*actionArea, queue, BMessenger(this), service};
  Listi::FileOperationFlow fileOperations{*actionArea, queue, clipboard, BMessenger(this)};
  std::unique_ptr<BFilePanel> pathListFolder;
  std::unique_ptr<Listi::TerminalDock> terminalDock;
  BMessenger cliQuitAlert;
  bool closeCLIOnQuit = false;
  bool operationsWindowSuspended = false;
  Listi::BackgroundCopyClose backgroundCopyClose;

  void PublishPlaces() {
    for (auto pane : panes)
      pane->SetPlaces(savedNavigation.Places(), savedNavigation.CanEditPlaces());
  }
  void Save() {
    // Only the initial browser persists a default layout for future sessions.
    if (sessionLayout)
      return;
    auto saved = prefs.Save();
    saved.what = kSavePreferences;
    saved.AddMessenger("origin", BMessenger(this));
    be_app->PostMessage(&saved);
  }
  bool PromptBlocksCommand() {
    if (!actionArea->Pending())
      return false;
    actionArea->FocusQuestion();
    return true;
  }
  void CloseAction() {
    actionArea->Close();
    clipboard.CancelPrompt();
    toolbar.Refresh(actionArea->Pending());
    split->Focus();
  }
  void AskInline(const char *text, const char *button, const BMessage &result,
                 const char *initial = nullptr) {
    if (!actionArea->Ask(text, button, result, initial))
      queue.ErrorInfo(B_TRANSLATE("Finish or cancel the open question first."));
  }
  void SetQuickView(bool enabled) {
    if (split->QuickView() != enabled) {
      if (!split->SetQuickView(enabled))
        return;
      ApplyWorkspace();
    }
    split->Focus();
  }
  void RefreshTerminalTabLabel(int side) {
    const auto id = terminalDock->OwnerTab(side);
    if (id > 0)
      terminalDock->UpdateTabLabel(side, split->Panel(side).FolderBar().DescribeTab(id));
  }
  bool LinkableWorkspace() const {
    return prefs.workspace == Workspace::tviskipt && !split->QuickView() &&
        split->Panel(0).Current() == PanelPage::Files && split->Panel(1).Current() == PanelPage::Files;
  }
  Listi::LinkedPanels::Tabs ActiveTabs() const {
    return {split->Panel(0).FolderBar().ActiveId(), split->Panel(1).FolderBar().ActiveId()};
  }
  void UpdateRenameCorrection() {
    const int side = split->Source();
    queue.SetCorrectableRename(split->Panel(side).Current() == PanelPage::Files
        ? fileOperations.CorrectableRename(*panes[side]) : 0);
  }
  void UpdateTransferTarget() {
    UpdateRenameCorrection();
    if (linked->Active()) linked->Update(panes, ActiveTabs(), LinkableWorkspace());
    // Wait for the initial folder read so its progress does not erase the notice.
    if (!detachedWorkNotice.empty() && !panes[0]->IsScanning()) {
      panes[0]->ShowNotice(detachedWorkNotice.c_str());
      detachedWorkNotice.clear();
    }
    for (int side = 0; side < 2; ++side) {
      auto *pane = panes[side];
      pane->ShowMediaHint(side == split->Source() && prefs.showMediaFolderHints &&
          split->Panel(side).Current() == PanelPage::Files && pane->MediaHintRevision() >= 0 &&
          !prefs.MediaHintDismissed(pane->Path(), pane->FolderIdentity().second));
      bool known = false;
      int32 versions = Listi::kUnknownVersions;
      if (pane->LocationValid() && !pane->IsSearchList()) {
        const auto [device, node] = pane->FolderIdentity();
        for (const auto &pair : historyPairs)
          if (strcmp(pane->Path(), pair.GetString("path", 0, "")) == 0 &&
              device == pair.GetInt64("node", 0, -1) && node == pair.GetInt64("node", 1, -1)) {
            known = true;
            versions = pair.GetInt32("versions", Listi::kUnknownVersions);
            break;
          }
      }
      panes[side]->SetHistoryHint(known, automaticEnabled, versions);
      // A store may return or receive new points while its source is not displayed.
      if (!known && probedFolders[side] != pane->Path())
        probedFolders[side].clear();
      if (known && probedFolders[side] != pane->Path() && !readingConfig)
        ReadHistoryConfig();
      if (tabLocations[side] != panes[side]->Path()) {
        tabLocations[side] = panes[side]->Path();
        split->Panel(side).FolderBar().UpdateLabel();
        RefreshTerminalTabLabel(side);
      }
    }
    const int source = split->Source();
    const char *current = panes[source]->Path();
    const bool copyTarget = split->Panel(source).Current() == PanelPage::Files &&
        panes[source]->LocationValid() && !panes[source]->IsSearchList() && current[0] == '/';
    const auto [device, node] = panes[source]->FolderIdentity();
    SetCopyFolder(copyTarget ? current : "", copyTarget
        ? Listi::NodeIdentity{int32_t(device), node} : Listi::NodeIdentity{});
    if (titleLocation != current) {
      titleLocation = current;
      const auto last = titleLocation.find_last_not_of('/');
      std::string leaf = "/";
      if (titleLocation == "@disks")
        leaf = B_TRANSLATE("Disks");
      else if (last != std::string::npos) {
        auto slash = titleLocation.rfind('/', last);
        size_t start = slash == std::string::npos ? 0 : slash + 1;
        leaf = titleLocation.substr(start, last - start + 1);
      }
      if (panes[source]->IsSearchList()) leaf = panes[source]->LocationLabel();
      Describe(leaf + " · Listi", titleLocation);
    }
    const auto &target = *panes[1 - source];
    const bool available = !prefs.SinglePane() && split->AllowsCommand(kCopy);
    const bool folder = !target.IsSearchList() && target.LocationValid() && strcmp(target.Path(), "@disks") != 0;
    const auto &selected = panes[source]->LastSelectionSummary();
    std::string estimate;
    if (available && folder && target.Path()[0] == '/' && !target.IsScanning() &&
        copyTarget && !panes[source]->IsScanning() && selected.selected) {
      std::optional<uint64_t> bytes;
      if (selected.selected == selected.files && !selected.unknown && !selected.overflow)
        bytes = selected.bytes;
      estimate = Listi::RoughCopyTime(target.FolderIdentity().first, bytes);
    }
    const auto& active = *panes[source];
    const bool offer = split->Panel(source).Current() == PanelPage::Files && active.LocationValid() &&
        !active.IsSearchList() && active.Path()[0] == '/' && active.SelectedFolder().empty() &&
        Listi::IsPlaybackName(active.SelectedPath());
    toolbar.SetPlayback(offer, offer && prefs.embeddedPlayback && Listi::PlaybackAvailable());
    toolbar.SetTransferTarget(source, available, folder ? target.Path() : nullptr, estimate.c_str());
  }
  void HideShortcutHint() {
    Listi::SetViewVisible(shortcutHint, false);
    shortcutHintUntil = 0;
  }
  void HintMouseCommand(uint32 action) {
    if (!prefs.shortcutHints || actionArea->Pending() || !split->AllowsCommand(action))
      return;
    auto *item = menu->FindItem(action);
    if (!item || !item->IsEnabled()) return;
    auto *focus = CurrentFocus();
    // In an editor or a shell the same keystroke can have another meaning.
    if (dynamic_cast<BTextView *>(focus) || terminalDock->HasFocus()) return;
    uint32 modifiers = 0;
    char key = item->Shortcut(&modifiers);
    std::string keys;
    if (key >= ' ' && key <= '~') {
      if (!(modifiers & B_NO_COMMAND_KEY)) keys += "Command+";
      if (modifiers & B_OPTION_KEY) keys += "Option+";
      if (modifiers & B_CONTROL_KEY) keys += "Control+";
      if (modifiers & B_SHIFT_KEY) keys += "Shift+";
      keys += char(std::toupper(static_cast<unsigned char>(key)));
    }
    if (char tab = Listi::WindowKeyFilter::TabShortcut(action, focus))
      keys = std::string("Command+Option+") + tab;
    if (const char *shortcut = Listi::WindowKeyFilter::DeleteShortcut(action)) {
      if (Listi::WindowKeyFilter::CanUseDeleteShortcut(action, focus))
        keys += (keys.empty() ? "" : " or ") + std::string(shortcut);
    }
    if (keys.empty()) return;
    shortcutHint->SetMessage((std::string(item->Label()) + ": " + keys).c_str());
    Listi::SetViewVisible(shortcutHint, true);
    shortcutHintUntil = system_time() + 2500000;
  }
  bool RunFileKeyAction(uint32 action, BView *focus) {
    if (menuTrackingDepth || actionArea->Pending())
      return false;
    // Run synchronously: another focus or selection must not retarget the key.
    split->FollowFocus(focus);
    if ((action == kDelete || action == kPermanentDelete) &&
        !panes[split->Source()]->FileListContains(focus))
      return false;
    UpdateTransferTarget();
    if (split->AllowsCommand(action) && menu->FindItem(action)->IsEnabled()) {
      BMessage command(action);
      MessageReceived(&command);
    }
    return true;
  }
  void ApplyWorkspace() {
    const bool einn = prefs.workspace == Workspace::einn;
    const bool switchSize = !wasEinn || *wasEinn != einn;
    if (wasEinn && switchSize)
      (*wasEinn ? einnFrame : wideFrame) = Frame();
    for (int side = 0; side < 2; ++side)
      split->Panel(side).ShowFolderTabs(prefs.alwaysFolderTabs);
    split->PlaceToolbars(toolbar.Middle(), !prefs.SinglePane() && toolbar.HasMiddle());
    toolbar.Arrange();
    split->ApplyWorkspace();
    terminalDock->SetPositionAvailable(!prefs.IsEinn());
    queue.SetCompact(prefs.SinglePane());
    ApplyOperationsPresentation();
    if (switchSize) {
      const auto saved = einn ? einnFrame : wideFrame;
      if (saved.IsValid()) {
        ResizeTo(saved.Width(), saved.Height());
        MoveTo(saved.LeftTop());
      } else {
        const auto screen = BScreen(this).Frame();
        ResizeTo(std::min(einn ? 540.f : 1140.f, screen.Width() - 32),
                 std::min(einn ? 320.f : 650.f, screen.Height() - 56));
      }
      MoveOnScreen();
      wasEinn = einn;
    }
    UpdateTransferTarget();
    // Fit the buttons after the rest of the workspace has its final geometry.
    toolbar.ApplyVisibility(actionArea->Pending());
  }
  void SetWorkspace(Workspace value) {
    if (prefs.workspace == value || !split->PrepareLayoutChange())
      return;
    prefs.workspace = value;
    prefs.singlePane = split->Source();
    ApplyWorkspace();
    if (!actionArea->Pending())
      split->Focus();
    Save();
  }
  void SyncRenameShortcut() {
    const auto &binding = Preferences::RenameBindings[prefs.renameBinding];
    auto *item = menu->FindItem(uint32(kRename));
    item->SetShortcut(binding.key, binding.modifiers);
  }
  void Apply() {
    for (auto p : panes) {
      p->Apply(prefs);
      p->Reload();
    }
    ApplyWorkspace();
  }
  void OpenSelectionPreview(const std::string &editPath) {
    if (split->InspectorDetached()) {
      split->OpenFloatingInspector(editPath);
      return;
    }
    ImagePreview *target;
    if (prefs.IsSmidja())
      target = split->OpenPanelPreview(1 - split->Source());
    else {
      SetQuickView(true);
      target = &split->Inspector();
    }
    if (target && !editPath.empty())
      target->BeginEditing(editPath);
  }

  bool HandleFolderTab(BMessage &message) {
    using namespace Listi;
    switch (message.what) {
    case kTabNew: case kTabDuplicate: case kTabClose: case kTabReopen:
    case kTabRename: case kTabNamed: case kTabLeft: case kTabRight:
    case kTabNext: case kTabPrevious: case kTabChoose: case kTabDetach: case kTabAlways:
    case kTabContext: case kTabOpposite:
      break;
    default:
      return false;
    }
    if (PromptBlocksCommand())
      return true;
    const int side = message.GetInt32("pane", split->Source());
    if (!split->ActivateFiles(side))
      return true;
    auto &bar = split->Panel(side).FolderBar();
    const int64 id = message.GetInt64("tab", bar.ActiveId());
    switch (message.what) {
    case kTabNew:
      if (const char *folder = message.GetString("contextFolder", nullptr))
        bar.OpenDirectory(folder);
      else
        bar.Change(kTabNew);
      break;
    case kTabContext: {
      BPoint where;
      if (bar.DescribeTab(id).empty() || message.FindPoint("where", &where) != B_OK)
        return true;
      BPopUpMenu context("Folder tab", false, false);
      auto *move = new BMenuItem(side == 0 ? B_TRANSLATE("Move tab to right pane") : B_TRANSLATE("Move tab to left pane"),
                                 new BMessage(kTabOpposite));
      context.AddItem(move);
      move->SetEnabled(!panes[1 - side]->IsHidden() &&
                       split->Panel(1 - side).Current() == PanelPage::Files);
      context.AddItem(new BMenuItem(B_TRANSLATE("Detach tab to Single window"), new BMessage(kTabDetach)));
      context.AddSeparatorItem();
      auto *close = new BMenuItem(B_TRANSLATE("Close tab"), new BMessage(kTabClose));
      context.AddItem(close);
      close->SetEnabled(bar.Count() > 1);
      if (auto *selected = context.Go(where, false, true)) {
        BMessage action(selected->Message()->what);
        action.AddInt32("pane", side);
        action.AddInt64("tab", id);
        PostMessage(&action);
      }
      return true;
    }
    case kTabAlways: {
      prefs.alwaysFolderTabs = !prefs.alwaysFolderTabs;
      BMessage delta(kSharedPreferences);
      delta.AddBool("alwaysFolderTabs", prefs.alwaysFolderTabs);
      delta.AddMessenger("origin", BMessenger(this));
      be_app->PostMessage(&delta);
      for (int index = 0; index < 2; ++index)
        split->Panel(index).ShowFolderTabs(prefs.alwaysFolderTabs);
      Save();
      return true;
    }
    case kTabRename: {
      BMessage accepted(kTabNamed);
      accepted.AddInt32("pane", side);
      accepted.AddInt64("tab", bar.ActiveId());
      accepted.AddBool("placeLabel", true);
      const auto tab = bar.Snapshot();
      AskInline(B_TRANSLATE("Name this tab:"), B_TRANSLATE("Save name"), accepted, tab.alias.c_str());
      return true;
    }
    case kTabNamed:
      if (message.GetInt64("tab", -1) == bar.ActiveId())
        bar.Rename(message.GetString("name", ""));
      break;
    case kTabOpposite: {
      auto tab = bar.CopyTab(id);
      const int other = 1 - side;
      if (!tab || !split->ActivateFiles(other))
        break;
      const auto placement = terminalDock->OpenPlacement(side, id);
      if (placement && !terminalDock->TransferTo(placement, *terminalDock, other)) {
        split->SetSource(side);
        queue.ErrorInfo(B_TRANSLATE("Cannot move the CLI to the opposite pane. The tab and CLI have not moved."));
        break;
      }
      split->Panel(other).FolderBar().InsertTransferred(std::move(*tab));
      bar.ReleaseTab(id);
      break;
    }
    case kTabDetach: {
      auto tab = bar.CopyTab(id);
      if (!tab || !openBrowser)
        break;
      BrowserRequest request{{}, std::move(tab), Frame().LeftTop() + BPoint(24, 24)};
      request.cliPlacement = terminalDock->OpenPlacement(side, id);
      if (request.cliPlacement)
        request.cliSource = BMessenger(this);
      if (queue.Busy() || clipboard.Busy())
        request.detachedWorkNotice = B_TRANSLATE("File operations continue in the original window.");
      if (openBrowser(std::move(request)))
        bar.ReleaseTab(id);
      break;
    }
    default:
      bar.Change(message.what, message.GetInt64("tab", -1));
    }
    for (int index = 0; index < 2; ++index)
      RefreshTerminalTabLabel(index);
    split->RefreshPanels();
    split->Focus();
    return true;
  }

  void MoveTabToWindow(const BMessage &message) {
    if (PromptBlocksCommand())
      return;
    const int side = message.GetInt32("pane", -1);
    if (side != 0 && side != 1)
      return;
    auto &bar = split->Panel(side).FolderBar();
    auto tab = bar.CopyTab(message.GetInt64("tab", -1));
    if (!tab)
      return;
    BMessenger address;
    if (message.FindMessenger("destination", &address) != B_OK ||
        !address.IsTargetLocal() || address == BMessenger(this) ||
        address.LockTargetWithTimeout(250000) != B_OK) {
      queue.ErrorInfo(B_TRANSLATE("The destination window is busy or closed. The tab has not moved."));
      return;
    }
    BLooper *looper = nullptr;
    address.Target(&looper);
    struct UnlockWindow {
      BLooper *looper;
      ~UnlockWindow() { looper->Unlock(); }
    } unlock{looper};
    auto *target = dynamic_cast<MainWindow *>(looper);
    if (!target || target->actionArea->Pending()) {
      queue.ErrorInfo(B_TRANSLATE("The destination window cannot accept a tab right now."));
      return;
    }
    const int dest = target->split->Source();
    if (target->split->Panel(dest).Current() != PanelPage::Files) {
      queue.ErrorInfo(B_TRANSLATE("Select a file panel in the destination window first."));
      return;
    }
    const auto placement = terminalDock->OpenPlacement(side, tab->id);
    if (placement && !terminalDock->TransferTo(placement, *target->terminalDock, dest)) {
      queue.ErrorInfo(B_TRANSLATE("Cannot move the CLI to that panel. The tab and CLI have not moved."));
      return;
    }
    const auto id = tab->id;
    target->split->Panel(dest).FolderBar().InsertTransferred(std::move(*tab));
    bar.ReleaseTab(id);
    RefreshTerminalTabLabel(side);
    target->RefreshTerminalTabLabel(dest);
    split->RefreshPanels();
    target->split->RefreshPanels();
    target->split->Focus();
    target->Activate();
  }

  void HandleNamedFolderLayout(const BMessage &message) {
    const int32 side = message.GetInt32("side", -1);
    if (side < 0 || side > 1 || PromptBlocksCommand()) return;
    Pane &pane = *panes[side];
    try {
      if (sessionLayout)
        throw std::runtime_error("Use the main browser window to save or apply a remembered folder layout.");
      const auto [device, inode] = pane.FolderIdentity();
      if (split->Panel(side).Current() != PanelPage::Files || !pane.LocationValid() ||
          std::string(pane.Path()) != message.GetString("folder", "") ||
          device != message.GetInt64("device", -1) || inode != message.GetInt64("inode", -1))
        throw std::runtime_error("The folder changed. Choose its layout again.");

      if (message.what == kSaveFolderLayout) {
        const auto view = pane.CaptureFolderLayout();
        BMessage accepted(message);
        accepted.what = kFolderLayoutNamed;
        accepted.AddInt32("mode", view.mode);
        view.StoreDetails(accepted);
        AskInline(B_TRANSLATE("Save this folder layout under a new name:"), B_TRANSLATE("Save layout"), accepted, "");
        return;
      }
      if (message.what == kFolderLayoutNamed) {
        const std::string raw = message.GetString("name", "");
        std::string name;
        try {
          name = ProfileName(raw);
          if (prefs.namedFolderLayouts.count(name))
            throw std::runtime_error("That layout name is in use. Choose a new name:");
        } catch (const std::runtime_error &error) {
          BMessage retry(message);
          retry.RemoveName("name");
          AskInline(error.what(), B_TRANSLATE("Save layout"), retry, raw.c_str());
          return;
        }
        if (prefs.namedFolderLayouts.size() >= 4096)
          throw std::runtime_error("Named folder layout limit reached.");
        FolderView view;
        view.mode = message.GetInt32("mode", 0);
        view.LoadDetails(message);
        prefs.namedFolderLayouts.emplace(name, std::move(view));
        for (auto panel : panes) panel->SetNamedFolderLayouts(prefs.namedFolderLayouts);
        pane.ShowStatus(B_TRANSLATE("Named folder layout saved."));
      } else {
        auto found = prefs.namedFolderLayouts.find(message.GetString("layout", ""));
        if (found == prefs.namedFolderLayouts.end())
          throw std::runtime_error("That named folder layout is no longer available.");
        if (prefs.folderViews.size() >= 4096 && !prefs.folderViews.count(pane.Path()))
          throw std::runtime_error("Folder view limit reached.");
        pane.ApplyFolderLayout(found->second);
        prefs.folderViews[pane.Path()] = found->second;
        for (auto panel : panes) panel->SetFolderViews(prefs.folderViews);
      }
      Save();
    } catch (const std::exception &error) {
      pane.ShowStatus(error.what());
    }
  }

  bool HandleNavigation(BMessage *m) {
    const int source = split->Source();
    switch (m->what) {
    case Listi::kLinkPanelRoots:
      if (linked->Active()) linked->Unlink();
      else if (LinkableWorkspace()) linked->Link(panes, ActiveTabs());
      break;
    case Listi::kReturnLinkedRoots:
      if (LinkableWorkspace()) linked->Return(panes);
      break;
    case kFilePanelFavorite:
    case kFilePanelFavoriteNamed:
      try {
        if (m->what == kFilePanelFavorite) {
          const auto &pane = *panes[source];
          const std::filesystem::path folder(pane.Path());
          if (!pane.LocationValid() || pane.IsSearchList() || Listi::IsVirtual(pane.Path()))
            throw std::runtime_error("Open an available local folder first.");
          const auto info = Listi::FavoriteFolderIdentity(folder);
          BMessage accepted(kFilePanelFavoriteNamed);
          accepted.AddString("folder", folder.c_str());
          accepted.AddInt64("device", info.st_dev);
          accepted.AddInt64("inode", info.st_ino);
          const auto leaf = folder.filename().string();
          AskInline((B_TRANSLATE("Favorite name for ") + folder.string()).c_str(), B_TRANSLATE("Add favorite"),
                    accepted, leaf.empty() ? B_TRANSLATE("Root") : leaf.c_str());
        } else {
          BPath settings;
          if (find_directory(B_USER_SETTINGS_DIRECTORY, &settings) != B_OK)
            throw std::runtime_error("Could not locate your Haiku settings folder.");
          const std::string name = m->GetString("name", "");
          auto result = Listi::AddFilePanelFavorite(settings.Path(), m->GetString("folder", ""),
              name, m->GetInt64("device", -1), m->GetInt64("inode", -1));
          if (result == Listi::FavoriteResult::NameInUse) {
            BMessage retry(*m);
            retry.RemoveName("name");
            AskInline(B_TRANSLATE("That favorite name is in use. Choose another:"), B_TRANSLATE("Add favorite"),
                      retry, name.c_str());
          } else {
            panes[source]->ShowStatus(result == Listi::FavoriteResult::Added
                ? B_TRANSLATE("Added to Haiku file panel favorites.") : B_TRANSLATE("This folder is already a favorite."));
          }
        }
      } catch (const std::exception &error) {
        PostMainWindowNotice(error.what());
      }
      break;
    case kPlaceAction:
    case kPlaceAccepted:
      try {
        if (m->what == kPlaceAccepted) {
          savedNavigation.EditPlace(*m);
          PublishPlaces();
        } else if (auto prompt = savedNavigation.PreparePlaceEdit(*m)) {
          AskInline(prompt->question.c_str(), prompt->button, prompt->accepted,
                    prompt->initial ? prompt->initial->c_str() : nullptr);
        }
      } catch (const std::exception &e) {
        PostMainWindowNotice(e.what());
      }
      break;
    case Listi::kPastePathPanel: try {
      auto &panel = split->Panel(source);
      auto &pane = *panes[source];
      if (panel.Current() != PanelPage::Files || !pane.LocationValid() ||
          pane.IsSearchList() || pane.IsScanning() || pane.Path()[0] != '/')
        throw std::runtime_error("Open a local working folder first.");
      std::string text;
      {
        Listi::ClipboardLock lock(be_clipboard);
        const auto *data = be_clipboard->Data();
        const void *bytes = nullptr;
        ssize_t size = 0;
        if (!data || data->FindData("text/plain", B_MIME_TYPE, &bytes, &size) != B_OK ||
            size <= 0 || size_t(size) > Listi::MaxPastedPathBytes)
          throw std::runtime_error("Copy a plain-text list of paths (up to 1 MiB) first.");
        text.assign(static_cast<const char *>(bytes), size_t(size));
      }
      panel.OpenPathList({}, pane.Path(), Listi::PathListFormat::Lines, std::move(text));
      split->RefreshPanels();
      split->Focus();
      break;
    } catch (const std::exception &e) {
      PostMainWindowNotice(e.what());
      break;
    }
    case Listi::kImportLineList:
    case Listi::kImportPathList: try {
      if (pathListFolder && pathListFolder->IsShowing()) {
        pathListFolder->Window()->Activate();
        break;
      }
      auto &panel = split->Panel(source);
      auto path = panes[source]->SelectedPath();
      if (panel.Current() != PanelPage::Files || path.empty() ||
          !panes[source]->SelectedFolder().empty()) {
        PostMainWindowNotice(B_TRANSLATE("Select one local path-list file first."));
        break;
      }
      auto ids = panes[source]->SelectedLocalIdentities(1);
      if (!ids.count(path)) {
        PostMainWindowNotice(B_TRANSLATE("Refresh and select a local path-list file."));
        break;
      }
      const bool lines = m->what == Listi::kImportLineList;
      BMessage accepted(Listi::kImportFromFolder);
      if (accepted.AddBool("lines", lines) != B_OK)
        throw std::runtime_error("Could not prepare path-list format.");
      accepted.AddString("list", path.c_str());
      accepted.AddInt64("device", ids.at(path).device);
      accepted.AddInt64("node", ids.at(path).inode);
      accepted.AddInt32("pane", source);
      BMessenger target(this);
      entry_ref start;
      const auto initial = get_ref_for_path(panes[source]->SearchRoot(), &start);
      pathListFolder = std::make_unique<BFilePanel>(B_OPEN_PANEL, &target,
          initial == B_OK ? &start : nullptr, B_DIRECTORY_NODE, false, &accepted,
          nullptr, true);
      pathListFolder->Window()->SetTitle(lines ? B_TRANSLATE("Choose working folder for LF path list")
                                               : B_TRANSLATE("Choose working folder for NUL path list"));
      pathListFolder->SetButtonLabel(B_DEFAULT_BUTTON, B_TRANSLATE("Import from this folder"));
      pathListFolder->Show();
      break;
    } catch (const std::exception &e) {
      PostMainWindowNotice(e.what());
      break;
    }
    case Listi::kImportFromFolder:
      if (source == m->GetInt32("pane", -1) && split->Panel(source).Current() == PanelPage::Files) {
        entry_ref ref;
        if (m->FindRef("refs", &ref) != B_OK) break;
        BPath folder(&ref);
        if (folder.InitCheck() != B_OK) {
          PostMainWindowNotice(B_TRANSLATE("Selected working folder is unavailable."));
          break;
        }
        split->Panel(source).OpenPathList(
            {m->GetString("list", ""), m->GetInt64("device", -1), m->GetInt64("node", -1)},
            folder.Path(), m->GetBool("lines", false) ? Listi::PathListFormat::Lines
                                                     : Listi::PathListFormat::Nul);
        split->RefreshPanels();
        split->Focus();
      }
      break;
    case kSearchEdit:
    case kSearchesSaved:
      savedNavigation.HandleSearchMessage(
          *m, searchWindow, {split->Panel(0).SearchMessenger(),
                            split->Panel(1).SearchMessenger()});
      break;
    case kPlacesSaved:
      if (savedNavigation.FinishPlaceSave(*m)) {
        if (m->HasString("error"))
          PostMainWindowNotice(m->GetString("error", B_TRANSLATE("Save failed.")));
        PublishPlaces();
      }
      break;
    case Listi::kQuickName: {
      const int32 pane = m->GetInt32("pane", source);
      if (pane >= 0 && pane < 2)
        Listi::OpenQuickName(BMessenger(this), quickNameWindow, pane, panes[pane]->Path());
      break;
    }
    case Listi::kRecentlyModified:
    case Listi::kRecentlyModifiedWindow: {
      const int32 pane = m->GetInt32("pane", source);
      if (pane < 0 || pane > 1 || split->Panel(pane).IsHidden()) break;
      if (m->what == Listi::kRecentlyModifiedWindow) {
        Listi::OpenRecentlyModified(BMessenger(this), recentlyModifiedWindow, pane);
      } else if (split->Panel(pane).OpenRecentlyModified()) {
        split->SetSource(pane);
        split->RefreshPanels();
        split->Focus();
      }
      break;
    }
    case Listi::kFlatView:
      split->OpenFlat(shelf.Model());
      break;
    case kFindSimilar: try {
      auto &panel = split->Panel(source);
      const auto path = panes[source]->SelectedPath();
      const auto ids = panes[source]->SelectedLocalIdentities(1);
      if (panel.Current() != PanelPage::Files || !ids.count(path) ||
          !panes[source]->SelectedFolder().empty())
        throw std::runtime_error("Select one local regular file first.");
      BMessage seed(kFindSimilar);
      if (seed.AddString("path", path.c_str()) != B_OK ||
          seed.AddInt64("device", ids.at(path).device) != B_OK ||
          seed.AddInt64("inode", ids.at(path).inode) != B_OK ||
          seed.AddInt32("pane", source) != B_OK)
        throw std::runtime_error("Could not prepare the selected file.");
      BMessenger target;
      if (prefs.IsSmidja()) {
        split->OpenSearch(savedNavigation.SearchStore());
        if (panel.Current() != PanelPage::Search)
          break;
        target = panel.SearchMessenger();
      } else {
        if (!searchWindow.IsValid())
          searchWindow = OpenFileSearch(BMessenger(this), source, panes[source]->SearchRoot(),
                                        savedNavigation.SearchStore());
        target = searchWindow;
      }
      if (target.SendMessage(&seed) != B_OK)
        throw std::runtime_error("Could not open the query builder.");
      break;
    } catch (const std::exception &e) {
      PostMainWindowNotice(e.what());
      break;
    }
    case kOfflineCatalog:
      Listi::OpenOfflineCatalog(panes[source]->Path());
      break;
    case kSearch:
      if (prefs.IsSmidja()) {
        split->OpenSearch(savedNavigation.SearchStore());
        break;
      }
      if (searchWindow.IsValid())
        searchWindow.SendMessage(kSearch);
      else
        searchWindow = OpenFileSearch(BMessenger(this), source,
                                      panes[source]->SearchRoot(), savedNavigation.SearchStore());
      break;
    case Listi::kOpenSearchList:
    case kRevealSearch: {
      int32 which = m->GetInt32("pane", -1);
      if (which < 0 || which > 1)
        break;
      if (split->QuickView() && source != which) {
        if (!split->SetQuickView(false))
          break;
        ApplyWorkspace();
      }
      if (!split->Panel(which).Select(PanelPage::Files))
        break;
      split->SetSource(which);
      split->RefreshPanels();
      if (prefs.SinglePane()) {
        prefs.singlePane = which;
        ApplyWorkspace();
        Save();
      }
      panes[which]->MessageReceived(m);
      if (backgroundCopyClose.Backgrounded()) RaiseWindow();
      else Activate();
      split->Focus();
      break;
    }
    default:
      return false;
    }
    return true;
  }

  bool HandleWorkspace(BMessage *m) {
    switch (m->what) {
    case Listi::kBrowseSelection:
      if (!PromptBlocksCommand() && !split->OpenSelectionView())
        panes[split->Source()]->ShowStatus(B_TRANSLATE("Select local files to browse in Quick view."));
      break;
    case kQuickView:
      if (split->CloseSelectionView()) break;
      if (!actionArea->Pending()) {
        if (split->InspectorDetached())
          split->OpenFloatingInspector({});
        else if (prefs.IsSmidja())
          split->TogglePanelPreview();
        else
          SetQuickView(!split->QuickView());
      }
      break;
    case kCloseQuickView:
      if (split->CloseSelectionView()) break;
      if (split->QuickView() && !actionArea->Pending())
        SetQuickView(false);
      break;
    case kPreviewToggle:
      if (split->ToggleInspector())
        Save();
      break;
    case Listi::kDetachInspector:
      if (!PromptBlocksCommand() && split->DetachInspector())
        ApplyWorkspace();
      break;
    case Listi::kDockInspector:
      if (split->DockInspector(*m))
        ApplyWorkspace();
      break;
    case kPreviewSelection:
      if (m->GetInt32("pane", -1) == split->Source() || split->HasPanelPreview())
        split->UpdatePreviews();
      break;
    case kSaveFolderLayout:
    case kFolderLayoutNamed:
    case kApplyFolderLayout:
      HandleNamedFolderLayout(*m);
      break;
    case kPaneDisplay:
      split->RememberPaneDisplay(*m);
      Save();
      break;
    case kWorkspace: {
      int32 value =
          m->GetInt32("workspace", m->GetBool("simple", false) ? 1 : 0);
      if (value >= 0 && value <= 3)
        SetWorkspace(static_cast<Workspace>(value));
    } break;
    case Listi::kSplitChanged:
      split->RememberWeights(prefs, split->QuickView());
      Save();
      break;
    case kToggleBank:
      if (toolbar.Toggle(actionArea->Pending()))
        Save();
      break;
    case kToggleFullBank:
      if (prefs.CanToggleFullActionButtons()) {
        prefs.fullActionButtons = !prefs.fullActionButtons;
        toolbar.Resize(Bounds().Width(), actionArea->Pending());
        Save();
      }
      break;
    case kOpenWorkspaceEditor:
      if (!PromptBlocksCommand())
        OpenWorkspaceEditor(BMessenger(this), prefs, m->GetBool("modules", false));
      break;
    case kApplyWorkspaceEditor: {
      BMessage previous, action;
      const bool changed = m->FindMessage("selectionAction", &action) == B_OK;
      if ((changed && (m->FindMessage("originalAction", &previous) != B_OK ||
                       !previous.HasSameData(prefs.selectionAction))) ||
          PromptBlocksCommand() || !split->ApplyWorkspaceEdit(*m)) {
        m->SendReply(kWorkspaceEditRejected);
        break;
      }
      if (changed) {
        prefs.selectionAction = action;
        BMessage shared(kSharedPreferences);
        shared.AddMessage("selectionAction", &action);
        be_app->PostMessage(&shared);
      }
      ApplyWorkspace();
      split->Focus();
      Save();
      m->SendReply(kWorkspaceEditApplied);
      break;
    }
    case kPreferences:
      OpenPreferences(BMessenger(this), prefs);
      break;
    case kSharedPreferences: {
      const Preferences before = prefs;
      prefs.ApplyShared(*m);
      if (before.menuPlacement != prefs.menuPlacement) UpdateMenuPlacement();
      if (before.renameBinding != prefs.renameBinding) SyncRenameShortcut();
      if (!prefs.embeddedPlayback) Listi::StopFolderPlayback(folderPlayer);
      if (!before.selectionAction.HasSameData(prefs.selectionAction)) toolbar.SyncSelectionAction();
      BMessage changes = prefs.SharedChanges(&before);
      changes.RemoveName("separateWindows");
      changes.RemoveName("alwaysFolderTabs");
      changes.RemoveName("operationsInWindow");
      changes.RemoveName("popupFeedback");
      changes.RemoveName("renameBinding");
      changes.RemoveName("menuPlacement");
      changes.RemoveName("shortcutHints");
      if (!prefs.shortcutHints) HideShortcutHint();
      changes.RemoveName("dismissMediaHint"); // Visibility only; no directory rescan needed.
      ApplyOperationsPresentation();
      if (!changes.IsEmpty())
        Apply();
      else if (before.alwaysFolderTabs != prefs.alwaysFolderTabs)
        for (int side = 0; side < 2; ++side)
          split->Panel(side).ShowFolderTabs(prefs.alwaysFolderTabs);
      break;
    }
    case kApplyPreferences: {
      BMessage delta;
      if (m->FindMessage("sharedChanges", &delta) == B_OK && !delta.IsEmpty()) {
        delta.what = kSharedPreferences;
        delta.AddMessenger("origin", BMessenger(this));
        be_app->PostMessage(&delta);
      }
      const auto previousPlacement = prefs.menuPlacement;
      prefs.ApplyDialog(*m);
      if (previousPlacement != prefs.menuPlacement) UpdateMenuPlacement();
      SyncRenameShortcut();
      if (!prefs.shortcutHints) HideShortcutHint();
      if (!prefs.embeddedPlayback) Listi::StopFolderPlayback(folderPlayer);
      Apply();
      Save();
      break;
    }
    default:
      return false;
    }
    return true;
  }

public:
  MainWindow(const Preferences &p, BMessenger svc,
             const Listi::SavedPlaces &saved, bool writable,
             const Listi::SavedSearches &queries, bool queriesWritable, BrowserRequest request, BrowserOpener open)
      : Listi::WorkingWindow(BRect(70, 70, 1170, 710), "Listi", "File manager",
                B_AUTO_UPDATE_SIZE_LIMITS),
        sessionLayout(request.localLayout || request.detached.has_value() || request.workingSet.has_value()), openBrowser(std::move(open)), prefs(p), service(svc),
        savedNavigation(svc, saved, writable, queries, queriesWritable, BMessenger(this)) {
    panes[0] = new Pane(0, prefs, shelf.Model());
    panes[1] = new Pane(1, prefs, shelf.Model());
    split = new Listi::WorkspaceSplit(*panes[0], *panes[1], prefs, *menu);
    auto *terminalSplit = new BSplitView(B_VERTICAL, 6);
    terminalDock = std::make_unique<Listi::TerminalDock>(
        terminalSplit, split, split->Panel(0), split->Panel(1), BMessenger(this));
    actionArea->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));
    actionArea->GroupLayout()->SetInsets(8, 6, 8, 6);
    actionArea->Hide();
    shortcutHint->Hide();
    BLayoutBuilder::Group<>(this, B_VERTICAL, 0)
        .Add(menu, 0)
        .Add(toolbar.Top(), 0)
        .Add(queue.TakeAttentionView(), 0)
        .AddGroup(B_HORIZONTAL, 0)
          .Add(toolbar.Left(), 0).Add(terminalSplit).Add(toolbar.Right(), 0)
        .End()
        .Add(linked, 0)
        .Add(folderPlayer, 0)
        .Add(actionArea, 0)
        .Add(queue.View(), 0)
        .Add(toolbar.Bottom(), 0)
        .Add(shortcutHint, 0);
    AddShortcut('F', B_COMMAND_KEY | B_OPTION_KEY, new BMessage(Listi::kQuickName));
    AddShortcut('U', B_COMMAND_KEY | B_SHIFT_KEY, new BMessage(Listi::kRecentlyModified));
    // Child visibility must not impose a transient maximum on the window.
    // Apply after attachment: Haiku replaces layout explicit-data proxies.
    GetLayout()->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNLIMITED));
    // Suspended tabs outlive the active panes' per-directory subscriptions.
    watch_node(nullptr, B_WATCH_MOUNT, BMessenger(this));
    queue.Start();
    AddCommonFilter(new Listi::WindowKeyFilter(
        [this](uint32 action, BView *focus) {
          return RunFileKeyAction(action, focus);
        }));

    SyncRenameShortcut();
    Apply();
    PublishPlaces();
    split->Focus();
    static std::once_flag restartHistory;
    std::call_once(restartHistory, [this] { queue.TakeRestartUndo(); });
    ++browserCount;
    if (request.workingSet) {
      const auto &savedWindow = *request.workingSet;
      SetWorkingSetName(savedWindow.GetString("workingSetName", ""));
      SetAlias(savedWindow.GetString("alias", ""));
      try {
        for (int side = 0; side < 2; ++side) {
          const auto panel = Listi::StoredItem(savedWindow, "panel", side);
          split->Panel(side).FolderBar().RestoreTabs(panel);
          terminalDock->RestoreStartFolder(side, panel.GetString("cliStartFolder", ""));
        }
      } catch (const std::exception &error) {
        const std::string notice = B_TRANSLATE("Window ") + std::to_string(savedWindow.GetInt32("setIndex", 1)) +
            B_TRANSLATE(" of working set '") + savedWindow.GetString("workingSetName", "") +
            B_TRANSLATE("' opened with incomplete tabs: ") + error.what();
        (new BAlert("Working set", notice.c_str(), B_TRANSLATE("Close")))->Go(nullptr);
      }
      split->SetSource(savedWindow.GetInt32("source", 0) == 1 ? 1 : 0);
      split->Focus();
      BRect frame;
      if (savedWindow.FindRect("frame", &frame) == B_OK && frame.IsValid()) {
        ResizeTo(frame.Width(), frame.Height());
        MoveTo(frame.LeftTop());
        MoveOnScreen();
      }
    }
    if (request.position) {
      MoveTo(*request.position);
      MoveOnScreen();
    }
    if (request.detached) {
      split->Panel(0).FolderBar().Adopt(std::move(*request.detached));
      detachedWorkNotice = std::move(request.detachedWorkNotice);
      if (request.cliPlacement) {
        bool transferred = false;
        // Queue() opens windows asynchronously. Never move a session the user
        // has since closed, restarted or placed elsewhere.
        if (request.cliSource.LockTargetWithTimeout(1000000) == B_OK) {
          BLooper *looper = nullptr;
          auto *source = dynamic_cast<MainWindow *>(request.cliSource.Target(&looper));
          if (source)
            transferred = source->terminalDock->TransferTo(request.cliPlacement, *terminalDock);
          looper->Unlock();
        }
        if (transferred)
          RefreshTerminalTabLabel(0);
        else {
          if (!detachedWorkNotice.empty())
            detachedWorkNotice += " ";
          detachedWorkNotice += B_TRANSLATE("CLI not transferred. Check the original window.");
        }
      }
    } else if (!request.path.empty()) {
      const int side = split->Source();
      panes[side]->Navigate(request.path.c_str());
      if (request.stdinPaths) {
        split->Panel(side).OpenPathList({}, request.path, request.nulPaths ? Listi::PathListFormat::Nul : Listi::PathListFormat::Lines,
                                       std::move(request.stdinPaths), true);
        split->RefreshPanels();
        split->Focus();
      }
    }
  }
  ~MainWindow() override {
    if (quickNameWindow.IsValid())
      quickNameWindow.SendMessage(B_QUIT_REQUESTED);
    if (recentlyModifiedWindow.IsValid()) {
      BMessage close(B_QUIT_REQUESTED);
      recentlyModifiedWindow.SendMessage(&close, (BHandler *)nullptr, 0);
    }
    stop_watching(BMessenger(this));
    if (--browserCount == 0)
      queue.SaveRestartUndo();
    BMessage closed(kBrowserClosed);
    closed.AddInt64("id", WindowId());
    be_app->PostMessage(&closed);
  }
  void FrameResized(float width, float height) override {
    BWindow::FrameResized(width, height);
    toolbar.Resize(width, actionArea->Pending());
  }

  status_t GetSupportedSuites(BMessage *m) override {
    Listi::AddWindowScriptingSuite(*m);
    return BWindow::GetSupportedSuites(m);
  }
  BHandler *ResolveSpecifier(BMessage *msg, int32 index, BMessage *spec,
                             int32 what, const char *property) override {
    if (Listi::IsWindowScriptProperty(property))
      return this;
    return BWindow::ResolveSpecifier(msg, index, spec, what, property);
  }
  void DispatchMessage(BMessage *message, BHandler *target) override {
    if (message->what == B_KEY_DOWN && !actionArea->Pending() && split->SelectionView() &&
        split->SelectionView()->StepKey(*message, CurrentFocus()))
      return;
    if (message->what == B_MOUSE_DOWN || message->what == B_KEY_DOWN) {
      auto *receiver = message->what == B_MOUSE_DOWN
                           ? dynamic_cast<BView *>(target) : CurrentFocus();
      split->FollowFocus(receiver);
    }
    // Haiku applies header sorting inside its native MouseUp handler.
    Pane *sortedPane = nullptr;
    if (message->what == B_MOUSE_UP) {
      auto *receiver = dynamic_cast<BView *>(target);
      if (receiver && receiver->Name() && strcmp(receiver->Name(), "title_view") == 0)
        for (auto *pane : panes)
          if (pane->FileListContains(receiver)) sortedPane = pane;
    }
    const bool quitting = message->what == B_QUIT_REQUESTED;
    BWindow::DispatchMessage(message, target);
    if (sortedPane) sortedPane->RememberChangedSort();
    if (!quitting)
      UpdateTransferTarget();
  }
  void ReadHistoryConfig() {
    if (readingConfig) { refreshConfig = true; return; }
    probedFolders = {panes[0]->Path(), panes[1]->Path()};
    readingConfig = Listi::RequestHistoryConfig(BMessenger(this), probedFolders);
  }
  void WindowActivated(bool active) override {
    BWindow::WindowActivated(active);
    if (active) ReadHistoryConfig();
  }
  void UpdateMenuPlacement() {
    // Haiku's tracking thread may still hold a submenu. Use the latest
    // preference state once tracking ends, not the first deferred edit.
    menuPlacementPending = menuTrackingDepth > 0;
    if (!menuPlacementPending) menu->SetMenuPlacement(prefs.menuPlacement);
  }
  void MenusEnded() override {
    BWindow::MenusEnded();
    if (find_thread(nullptr) == Thread() && menuTrackingDepth > 0) {
      --menuTrackingDepth;
      if (menuTrackingDepth == 0 && menuPlacementPending) UpdateMenuPlacement();
    }
  }
  // BMessage owns a copy of the path. Compare the bytes and the original
  // directory identity, not the addresses of the two character buffers.
  static bool SameMediaFolder(const Pane &pane, const BMessage &request) {
    const auto [device, node] = pane.FolderIdentity();
    return device >= 0 && node >= 0 && !strcmp(pane.Path(), request.GetString("path", "")) &&
           device == request.GetInt64("device", -1) && node == request.GetInt64("node", -1);
  }

  // Menu availability is advisory. Check again at dispatch for toolbar,
  // shortcut, context-menu and queued commands, including a CLI restart.
  struct PackageActions {
    Listi::Capability capability;
    const char *package;
    std::initializer_list<uint32> commands;
  };
  static const auto &PackageCommands() {
    static const PackageActions actions[] = {
        {Listi::Capability::Tools, "listi_tools",
         {kTerminal, Listi::kLeftCLI, Listi::kRightCLI, Listi::kShowFloatingTerminal,
          Listi::kOpenWorkingSet, Listi::kSaveWorkingSet, Listi::kAutomaticHistorySettings, kFileBoard}},
        // Film browsing works without playback. FilmWindow checks on invocation.
        {Listi::Capability::Media, "listi_media",
         {Listi::kAlbumPanel, Listi::kFolderPlay, Listi::kAudiobooksView,
          Listi::kPodcastsView, Listi::kOrganizeMedia}},
        {Listi::Capability::Network, "listi_net", {Listi::kGitHubAccount, Listi::kDownloadSubtitles}},
        {Listi::Capability::Calendar, "listi_inspect", {kPhotoCalendar, kPhotoCalendarRecursive}}};
    return actions;
  }
  std::map<uint32, std::string> packageLabels;
  void MenusBeginning() override {
    BWindow::MenusBeginning();
    if (auto *bar = KeyMenuBar()) {
      for (const auto &group : PackageCommands()) {
        const bool missing = !Listi::PluginIssue(group.capability).empty();
        for (auto action : group.commands) {
          auto *item = bar->FindItem(action);
          if (!item) continue;
          if (missing) {
            const auto &label = packageLabels.emplace(action, item->Label()).first->second;
            item->SetLabel((label + " (" + group.package + " required)").c_str());
          } else if (auto it = packageLabels.find(action); it != packageLabels.end()) {
            item->SetLabel(it->second.c_str());
            packageLabels.erase(it);
          }
        }
      }
    }
    // Native tracking and shortcut dispatch both begin on the window looper.
    // A caller locking the window to inspect its commands starts no tracker.
    if (find_thread(nullptr) == Thread()) ++menuTrackingDepth;
    split->FollowFocus(CurrentFocus());
    UpdateTransferTarget();
    RefreshMenuCommands();
  }
  void RefreshMenuCommands() {
    menu->FindItem(Listi::kLinkPanelRoots)->SetEnabled(LinkableWorkspace());
    menu->FindItem(Listi::kLinkPanelRoots)->SetMarked(linked->Active());
    menu->FindItem(Listi::kReturnLinkedRoots)->SetEnabled(linked->Active());
    const auto &pane = *panes[split->Source()];
    const char *path = pane.Path();
    const auto page = split->Panel(split->Source()).Current();
    menu->SetCollectionRules(savedNavigation.Searches(), page == PanelPage::Collection
        ? BMessenger(split->Panel(split->Source()).Page(page)) : BMessenger());
    const bool flat = page == PanelPage::Flat;
    const auto &bar = split->Panel(split->Source()).FolderBar();
    const bool filePage = page == PanelPage::Files;
    menu->FindItem(kPreviewProjectTemplate)->SetEnabled(filePage && pane.LocationValid() && !pane.IsScanning() && !pane.IsSearchList() && pane.Path()[0] == '/' && pane.FolderIdentity().second >= 0);
    menu->FindItem(kPeekFolder)->SetEnabled(filePage && Listi::CanPeekSelectedFolder(pane));
    const bool localFolder = filePage && pane.LocationValid() && !pane.IsSearchList() && path[0] == '/';
    menu->FindItem(Listi::kPastePathPanel)->SetEnabled(localFolder && !pane.IsScanning());
    menu->FindItem(Listi::kAlbumPanel)->SetEnabled(localFolder && !pane.IsScanning() && !Listi::IsVirtual(path));
    menu->FindItem(Listi::kFilmBrowser)->SetEnabled(localFolder);
    for (auto command : {Listi::kAudiobooksView, Listi::kPodcastsView})
      menu->FindItem(command)->SetEnabled(localFolder);
    menu->FindItem(Listi::kFolderPlay)->SetEnabled(localFolder && prefs.embeddedPlayback);
    menu->FindItem(kPhotoCalendar)->SetEnabled(localFolder);
    menu->FindItem(kPhotoCalendarRecursive)->SetEnabled(localFolder);
    const bool localMediaFolder = localFolder && !pane.IsScanning() && pane.FolderIdentity().second >= 0;
    menu->FindItem(Listi::kOrganizeMedia)->SetEnabled(localMediaFolder);
    menu->FindItem(Listi::kDownloadSubtitles)->SetEnabled(localMediaFolder &&
        !pane.SelectedPath().empty() && pane.SelectedFolder().empty());
    menu->FindItem(Listi::kInspectMediaFolder)->SetEnabled(localFolder &&
        !pane.IsScanning() && pane.FolderIdentity().second >= 0);
    menu->FindItem(Listi::kBrowseSelection)->SetEnabled(filePage && !split->SelectionView() &&
        !actionArea->Pending() && Listi::SelectionQuickView::CanOpen(pane));
    menu->FindItem(kInspectFilePair)->SetEnabled(filePage && !actionArea->Pending() &&
        Listi::SelectedPairForInspection(pane).has_value());
    menu->FindItem(kRestorePreviousSelection)->SetEnabled(filePage && pane.CanRestorePreviousSelection());
    menu->FindItem(kSelectDngFamily)->SetEnabled(filePage && pane.CanSelectDngFamily());
    for (uint32 preset : {kMusicColumns, kMailColumns}) {
      auto *item = menu->FindItem(preset);
      const int64 revision = filePage ? pane.ColumnPresetRevision(preset) : -1;
      auto *toggle = new BMessage(preset);
      toggle->AddInt32("pane", split->Source());
      toggle->AddInt64("scan", revision);
      item->SetMessage(toggle);
      item->SetMarked(revision >= 0 && preset == pane.ActiveColumnPreset());
      item->SetEnabled(revision >= 0);
    }
    menu->FindItem(kFileBoard)->SetEnabled(localFolder);
    auto *filterSelection = menu->FindItem(kSelectFilter);
    auto *useFilter = new BMessage(kSelectFilter);
    filterSelection->SetEnabled(filePage && pane.BindFilterSelection(*useFilter));
    filterSelection->SetMessage(useFilter);
    menu->SetTabDestinations(WindowId(), split->Source(), bar.ActiveId(), filePage);
    const auto &other = *panes[1 - split->Source()];
    menu->FindItem(kCheckCopy)->SetEnabled(!prefs.SinglePane() && split->AllowsCommand(kCheckCopy) &&
        pane.SelectionRevision() >= 0 && pane.LastSelectionSummary().selected && path[0] == '/' &&
        other.LocationValid() && !other.IsScanning() && other.Path()[0] == '/');
    menu->FindItem(kDeferCopy)->SetEnabled(!prefs.SinglePane() && split->AllowsCommand(kDeferCopy) &&
        menu->FindItem(kCopy)->IsEnabled());
    menu->FindItem(kCopyToWindow)->SetEnabled(filePage || flat);
    for (uint32 cmd : {Listi::kTabNew, Listi::kTabDuplicate, Listi::kTabRename,
                       Listi::kTabDetach, Listi::kTabAlways})
      menu->FindItem(cmd)->SetEnabled(filePage);
    for (uint32 cmd : {Listi::kTabPrevious, Listi::kTabNext, Listi::kTabClose})
      menu->FindItem(cmd)->SetEnabled(filePage && bar.Count() > 1);
    menu->FindItem(Listi::kTabLeft)->SetEnabled(filePage && bar.Index() > 0);
    menu->FindItem(Listi::kTabRight)->SetEnabled(filePage && bar.Index() + 1 < bar.Count());
    menu->FindItem(Listi::kTabReopen)->SetEnabled(filePage && bar.CanReopen());
    menu->FindItem(Listi::kTabAlways)->SetMarked(prefs.alwaysFolderTabs);
    const auto selectedPath = pane.SelectedPath();
    menu->FindItem(kReviewBeforeMove)->SetEnabled(filePage && pane.SelectionRevision() >= 0 &&
        !selectedPath.empty() && selectedPath.front() == '/' && pane.SelectedFolder().empty() &&
        !pane.IsSearchList());
    menu->FindItem(kFindSimilar)->SetEnabled(filePage && !selectedPath.empty() &&
        selectedPath.front() == '/' && pane.SelectedFolder().empty());
    menu->FindItem(kSelectedBrowser)->SetEnabled(filePage && !pane.SelectedFolder().empty());
    menu->SetFolderTree(page == PanelPage::Files && pane.CanToggleTree(),
                        SidebarHasTree(pane.Sidebar()));
    const bool canSaveClipboard =
        !pane.IsSearchList() && !actionArea->Pending() && Listi::CanSaveClipboardIn(path);
    const bool allowFileHistory = filePage && !actionArea->Pending();
    if (auto *paste = menu->FindItem(kClipboardPaste))
      paste->SetEnabled(!pane.IsSearchList());
    int64 undoStep = 0, redoStep = 0;
    const auto undo = allowFileHistory ? queue.FileHistoryLabel(false, nullptr, &undoStep) : "";
    const auto redo = allowFileHistory ? queue.FileHistoryLabel(true, nullptr, &redoStep) : "";
    menu->SetFileActions(pane.CurrentView(), flat, split->CanOpenFlat(),
                         canSaveClipboard, undo, undoStep, redo, redoStep);
  }

  void PresentQueueEvents() {
    for (auto &done : queue.TakeEvents(prefs.copyCompletionSound)) {
      if (done.what == kOperationErrorDismissed) {
        for (auto *p : panes)
          p->MessageReceived(&done);
        continue;
      }
      queue.PresentEvent(done);
      if (done.what != kJobDone)
        continue;
      clipboard.JobFinished(done);
      fileOperations.JobFinished(done);
      UpdateRenameCorrection();
      if (queue.ErrorDismissed(done.GetInt64("operation", 0),
                               done.GetString("onlyFailedFile", "")))
        done.AddBool("errorDismissed", true);
      for (auto p : panes)
        p->MessageReceived(&done);
      shelf.Refresh();
    }
    SetLiveVolumeJobs(queue.LiveVolumeJobs());
  }

  bool BackgroundCopyBlocked() {
    return operationsWindowSuspended || clipboard.Busy() || HasCLIs() ||
        actionArea->Pending() || PreferencesOpenFor(BMessenger(this)) ||
        savedNavigation.Saving() || !EditorsAllowClose();
  }

  bool EditorsAllowClose() {
    return split->FloatingInspectorAllowsQuit() && InspectorEditorsAllowQuit(this);
  }

  bool OfferBackgroundCopy() {
    if (backgroundCopyClose.PromptPending()) return true;
    const auto work = queue.WorkForWindowClose();
    if (work != Listi::CloseWork::LocalCopies || BackgroundCopyBlocked())
      return false;
    const int64 ticket = backgroundCopyClose.Offer(work);
    if (!ticket) return false;
    auto *answer = new BMessage(kConfirmBackgroundCopy);
    answer->AddInt64("ticket", ticket);
    auto *alert = new CloseAlert(BMessenger(this), answer, B_TRANSLATE("Continue local copies?"),
        B_TRANSLATE("The file browser will be hidden. Your copies and their results will stay in "
                    "Operations. Use Show browser to reopen this window."), B_TRANSLATE("Continue in Operations"));
    alert->ShowPrompt();
    return true;
  }

  void ConfirmBackgroundCopy(BMessage &message) {
    const auto ticket = message.GetInt64("ticket", 0);
    if (message.IsSourceRemote() || !backgroundCopyClose.MatchesPrompt(ticket)) return;
    const bool accepted = message.GetInt32("which", 0) == 1;
    if (!backgroundCopyClose.Confirm(ticket, accepted, queue.WorkForWindowClose(),
                                    accepted && BackgroundCopyBlocked(), [this] {
          queue.SetSeparateWindow(true);
          return queue.SetOwnerBackgrounded(true);
        })) {
      if (accepted) {
        ApplyOperationsPresentation();
        ShowQuitBlocker(B_TRANSLATE("This window cannot continue in Operations. Check its open work and try again."));
      }
      return;
    }
    SetBackgroundOperations(true);
    Hide();
  }

  void ApplyOperationsPresentation() {
    actionArea->SetPopup(prefs.popupFeedback);
    shelf.SetPopupFeedback(prefs.popupFeedback);
    queue.SetPopupFeedback(prefs.popupFeedback);
    queue.SetSeparateWindow(backgroundCopyClose.SeparateOperations(prefs.operationsInWindow,
                                                                  operationsWindowSuspended));
    if (backgroundCopyClose.Backgrounded() && !operationsWindowSuspended)
      queue.SetOwnerBackgrounded(true);
  }

  void RaiseWindow() override {
    if (backgroundCopyClose.Backgrounded()) {
      backgroundCopyClose.Restore();
      if (IsHidden()) Show();
      queue.SetOwnerBackgrounded(false);
      SetBackgroundOperations(false);
      ApplyOperationsPresentation();
    }
    WorkingWindow::RaiseWindow();
  }

  bool CheckQuitBlockers(bool windowClose = false) {
    if (PreferencesOpenFor(BMessenger(this))) {
      ShowQuitBlocker(B_TRANSLATE("Apply or close this window's preferences first."));
      return false;
    }
    if (savedNavigation.Saving()) {
      ShowQuitBlocker(B_TRANSLATE("Saved places or searches are still being written. Wait for the write to finish, then try again."));
      return false;
    }
    if (queue.Busy() || clipboard.Busy()) {
      queue.Show();
      if (windowClose && OfferBackgroundCopy()) return false;
      ShowQuitBlocker(B_TRANSLATE("File operations are pending. Let them finish or cancel them in Operations. For a waiting job, use Cancel selected."));
      return false;
    }
    if (!EditorsAllowClose()) {
      ShowQuitBlocker(B_TRANSLATE("This window's editor has unsaved changes or is busy. Check the editor before closing this window."));
      return false;
    }
    return true;
  }

  void SuspendOperationsWindow(bool suspend) {
    operationsWindowSuspended = suspend;
    ApplyOperationsPresentation();
  }

  bool HasCLIs() const { return terminalDock->HasSessions(); }
  bool CloseCLIs() {
    if (terminalDock->CloseSessions())
      return true;
    ShowQuitBlocker(B_TRANSLATE("A CLI session could not be closed. Close it from its CLI toolbar, then try again."));
    return false;
  }

  bool QuitRequested() override {
    if (!operationsWindowSuspended && backgroundCopyClose.PromptPending())
      return false;
    const bool closeCLI = std::exchange(closeCLIOnQuit, false);
    if (!CheckQuitBlockers(true))
      return false;
    if (browserCount == 1) {
      if (!CheckSharedQuitBlockers())
        return false;
    }
    if (HasCLIs()) {
      if (!closeCLI) {
        if (!cliQuitAlert.IsValid())
          cliQuitAlert = ConfirmClosingCLIs(BMessenger(this), kConfirmWindowCLIQuit, false);
        return false;
      }
      if (!CloseCLIs())
        return false;
    }
    if (clipboard.ArchivePromptPending())
      CloseAction();
    return true;
  }
  void MessageReceived(BMessage *m) override {
    if (m->GetBool(Listi::kMouseCommand, false)) {
      m->RemoveName(Listi::kMouseCommand); // never forward provenance to a later action
      HintMouseCommand(m->what);
    }
    for (const auto &group : PackageCommands()) {
      if (std::find(group.commands.begin(), group.commands.end(), m->what) == group.commands.end())
        continue;
      const auto issue = Listi::PluginIssue(group.capability);
      if (!issue.empty()) {
        PostMainWindowNotice(issue.c_str());
        return;
      }
      break;
    }
    if (m->what == Listi::kGitHubAccount) {
      Listi::OpenGitHubAccount();
      return;
    }
    // The existing periodic queue wake also covers a dropped notification.
    const auto epoch = Listi::gitHubEpoch.load();
    const auto changes = Listi::GitHubObservations::changes.load();
    const auto ftpChanges = Listi::ftpSnapshotChanges.load();
    if (ftpChanges != observedFtpChanges || changes != observedGitHubChanges || epoch != observedGitHubEpoch) {
      observedFtpChanges = ftpChanges;
      observedGitHubChanges = changes;
      for (auto *pane : panes) pane->ClearStaleComparison();
    }
    const auto purge = Listi::GitHubObservations::privatePurge.load();
    if (epoch != observedGitHubEpoch || purge != observedGitHubPurge) {
      const bool clear = Listi::gitHubLastLogout.load() > observedGitHubEpoch || purge != observedGitHubPurge;
      observedGitHubPurge = purge;
      observedGitHubEpoch = epoch;
      for (int side = 0; side < 2; ++side) {
        if (clear) {
          split->Panel(side).FolderBar().ForgetGitHub();
          panes[side]->ForgetGitHub();
        } else if (Listi::GitHubPath(panes[side]->Path()))
          panes[side]->Reload();
      }
      split->UpdatePreviews();
    }
    if (m->what == Listi::kGitHubChanged) return;
    if (m->what == B_DEVICE_UPDATE) {
      queue.MountsChanged();
      return;
    }
    if (m->what == B_NODE_MONITOR && m->GetInt32("opcode", 0) == B_DEVICE_MOUNTED)
      queue.MountsChanged();
    if (m->what == B_NODE_MONITOR && m->GetInt32("opcode", 0) == B_DEVICE_UNMOUNTED) {
      for (int side = 0; side < 2; ++side) {
        split->Panel(side).FolderBar().ForgetUnmountedDevice(m->GetInt32("device", -1));
        RefreshTerminalTabLabel(side);
      }
      return;
    }
    if (m->what == kConfirmBackgroundCopy) {
      ConfirmBackgroundCopy(*m);
      return;
    }
    if (m->what == kOpenCopyDestination) {
      if (m->IsSourceRemote() || PromptBlocksCommand()) return;
      const char *path = m->GetString("path", "");
      const Listi::VisitPosition::Identity expected{m->GetInt32("device", -1),
                                                   m->GetInt64("node", -1)};
      auto &volumes = Listi::InterruptedVolumes();
      char resolved[PATH_MAX];
      struct stat folder;
      if (*path != '/' || expected.first < 0 || expected.second < 0 ||
          volumes.ContainsDevice(expected.first) || volumes.ContainsResolved(path) ||
          !realpath(path, resolved) || stat(resolved, &folder) || !S_ISDIR(folder.st_mode) ||
          folder.st_dev != expected.first || int64(folder.st_ino) != expected.second) {
        queue.ErrorInfo(B_TRANSLATE("The copy destination has changed or is unavailable. No tab was opened."));
        return;
      }
      const int side = split->Source();
      auto &panel = split->Panel(side);
      if (!panel.Select(PanelPage::Files)) return;
      panel.FolderBar().OpenDirectory(resolved, &expected);
      RefreshTerminalTabLabel(side);
      RaiseWindow();
      split->Focus();
      return;
    }
    if (m->what == kRestoreCopyOwner) {
      if (!m->IsSourceRemote() && backgroundCopyClose.Backgrounded()) {
        RaiseWindow();
        if (m->GetBool("dismissOperations", false) && prefs.operationsInWindow &&
            !operationsWindowSuspended)
          queue.Collapse();
      }
      return;
    }
    if (m->what == kConfirmWindowCLIQuit) {
      cliQuitAlert = {};
      if (m->GetInt32("which", 0) == 1)
        closeCLIOnQuit = PostMessage(B_QUIT_REQUESTED) == B_OK;
      return;
    }
    if (m->what == Listi::kReadHistoryConfig) {
      readingConfig = false;
      if (refreshConfig) {
        // This result may predate the refresh requested while it was in flight.
        refreshConfig = false;
        ReadHistoryConfig();
        return;
      }
      historyPairs = Listi::HistoryPairs(*m);
      automaticEnabled = m->GetBool("enabled", false);
      return;
    }
    if (m->what == kMoveTabToWindow) {
      MoveTabToWindow(*m);
      return;
    }
    if (m->what == kQuitListi) {
      be_app->PostMessage(B_QUIT_REQUESTED);
      return;
    }
    if (m->what == kNewBrowser || m->what == kSelectedBrowser) {
      const int side = split->Source();
      auto &pane = *panes[side];
      if (m->what == kSelectedBrowser && split->Panel(side).Current() != PanelPage::Files)
        return;
      std::string path = m->what == kNewBrowser ? pane.SearchRoot() : pane.SelectedFolder();
      if (const char *folder = m->GetString("contextFolder", nullptr);
          folder && (side != m->GetInt32("pane", -1) || path != folder))
        return;
      if (!path.empty() && openBrowser)
        openBrowser({path, {}, Frame().LeftTop() + BPoint(24, 24)});
      return;
    }
    if (m->what == Listi::kCaptureWorkingWindow) {
      try {
        BMessage snapshot(Listi::kCaptureWorkingWindow);
        WorkspaceLayout savedLayout = prefs;
        split->RememberWeights(savedLayout, split->QuickView());
        savedLayout.Archive(snapshot);
        Listi::CheckStoredField(snapshot.AddBool("visibleButtons", prefs.ActionButtonsVisible()));
        Listi::CheckStoredField(snapshot.AddInt32("source", split->Source()));
        Listi::CheckStoredField(snapshot.AddString("alias", Alias().c_str()));
        Listi::CheckStoredField(snapshot.AddRect("frame", Frame()));
        for (int side = 0; side < 2; ++side) {
          auto panel = split->Panel(side).FolderBar().ArchiveTabs();
          const auto &folder = terminalDock->StartFolder(side);
          if (!folder.empty())
            Listi::CheckStoredField(panel.AddString("cliStartFolder", folder.c_str()));
          Listi::CheckStoredField(snapshot.AddMessage("panel", &panel));
        }
        m->SendReply(&snapshot);
      } catch (const std::exception &) {
        m->SendReply(B_ERROR);
      }
      return;
    }
    if (m->what == Listi::kApplyCollectionRule) {
      if (PromptBlocksCommand()) return;
      const auto &panel = split->Panel(split->Source());
      BMessenger expected;
      BMessage requested, current;
      if (m->FindMessage("rule", &requested) != B_OK) return;
      const auto *rule = savedNavigation.Searches().Find(requested.GetString("name", ""));
      if (panel.Current() != PanelPage::Collection ||
          m->FindMessenger("collection", &expected) != B_OK ||
          expected != BMessenger(panel.Page(PanelPage::Collection)) ||
          !rule || !rule->WriteTo(current) || !current.HasSameData(requested, true, true)) {
        PostMainWindowNotice(B_TRANSLATE("The collection or saved rule changed. Choose the rule again."));
        return;
      }
      auto &page = *panel.Page(PanelPage::Collection);
      if (rule->IsCollectionSizeRule()) Listi::ApplyCollectionSizeRule(page, rule->request);
      else if (rule->IsCollectionNameRule()) Listi::ApplyCollectionNameRule(page, rule->request.expression);
      return;
    }
    if (m->what == Listi::kSendSelection) {
      if (PromptBlocksCommand()) return;
      const auto side = split->Source();
      auto &pane = *panes[side];
      try {
        BMessage requested;
        const auto actions = SelectionLibrary(prefs.selectionAction);
        if (m->FindMessage("configured", &requested) != B_OK ||
            std::none_of(actions.begin(),actions.end(),[&](const auto &action){return requested.HasSameData(action);}))
          throw std::runtime_error("This selection action has been changed or removed.");
        const auto &panel = split->Panel(side);
        if (panel.Current() == PanelPage::Collection) {
          Listi::SendSelection(requested, Listi::SelectedCollectionDocuments(*panel.Page(PanelPage::Collection)));
          return;
        }
        if (panel.Current() != PanelPage::Files || pane.IsScanning() || !pane.LocationValid())
          throw std::runtime_error("Select files in a ready local file panel.");
        const auto &model = pane.ExportModel();
        std::vector<Listi::SelectionDocument> files;
        for (const auto *row : pane.DisplayedRows()) {
          if (row->parent || !model.IsSelected(row->path)) continue;
          files.push_back({row->path, row->device, row->node, row->size, row->modified});
        }
        if (files.size() != pane.Selected().size())
          throw std::runtime_error("Refresh the panel and select the files again.");
        Listi::SendSelection(requested, files);
      } catch (const std::exception &error) {
        if (split->Panel(side).Current() == PanelPage::Collection)
          PostMainWindowNotice(error.what());
        else
          pane.ShowStatus(error.what());
      }
      return;
    }
    if (m->what == Listi::kCommandPalette || m->what == Listi::kPaletteAction) {
      if (PromptBlocksCommand()) return;
      RefreshMenuCommands();
      const int side = split->Source();
      try {
        if (m->what == Listi::kCommandPalette)
          Listi::OpenCommandPalette(*this, *menu, savedNavigation.Places(), panes[side]->RecentFolders(), side);
        else if (!Listi::InvokePaletteAction(*menu, *m))
          panes[side]->ShowStatus(B_TRANSLATE("That action is no longer available."));
      } catch (const std::exception &error) {
        queue.ErrorInfo(error.what());
      }
      return;
    }
    if (m->what == Listi::kPaletteFolder) {
      const auto side = m->GetInt32("side", -1);
      if (!PromptBlocksCommand() && side == split->Source() && split->ActivateFiles(side))
        panes[side]->Navigate(m->GetString("path", ""));
      return;
    }
    if (m->what == Listi::kOpenWorkingSet || m->what == Listi::kSaveWorkingSet) {
      Listi::ShowWorkingSets(*this, m->what == Listi::kSaveWorkingSet, openBrowser, m->GetString("setName", ""));
      return;
    }
    if (HandleFolderTab(*m) || HandleWindowAction(m))
      return;
    if (m->what == Listi::kOpenOfflineGuide) {
      Listi::OpenOfflineGuide(m->GetString("chapter", "index.md"));
      return;
    }
    if (m->what == kAboutListi) {
      std::string text = "Listi " LISTI_PACKAGE_VERSION "\nBuild: " LISTI_BUILD_ID;
      struct utsname os {};
      text += B_TRANSLATE("\nSystem: ");
      if (uname(&os) == 0)
        text += std::string(os.sysname) + " " + os.release + " " + os.version +
                B_TRANSLATE("\nArchitecture: ") + os.machine;
      else
        text += B_TRANSLATE("unknown\nArchitecture: unknown");
      text += "\nABI: " __HAIKU_ARCH_ABI;
      text += std::string(B_TRANSLATE("\nWorkspace: ")) + WorkspaceName(prefs.workspace);
      for (int i = 0; i < (prefs.SinglePane() ? 1 : 2); ++i) {
        text += i == 0 ? B_TRANSLATE("\nPanel 1: ") : B_TRANSLATE("\nPanel 2: ");
        switch (split->Panel(i).Current()) {
        case PanelPage::Collection: text += B_TRANSLATE("Saved collection"); break;
        case PanelPage::Imported: text += B_TRANSLATE("Imported path list"); break;
        case PanelPage::RecentlyModified: text += B_TRANSLATE("Recently modified"); break;
        case PanelPage::Flat: text += B_TRANSLATE("Flat View"); break;
        case PanelPage::Search: text += B_TRANSLATE("Search"); break;
        case PanelPage::Album: text += B_TRANSLATE("Album panel"); break;
        case PanelPage::Media: text += B_TRANSLATE("Media Mode"); break;
        case PanelPage::History: text += B_TRANSLATE("Folder history"); break;
        case PanelPage::Preview: text += B_TRANSLATE("Preview"); break;
        case PanelPage::Files: text += ViewModeLabel(panes[i]->CurrentView()); break;
        }
      }
      auto *about = new BAlert("About Listi", text.c_str(), B_TRANSLATE("Close"),
                               B_TRANSLATE("Copy diagnostic information"));
      if (about->Go() == 1) {
        try {
          Listi::PutPathsAsText({text});
        } catch (const std::exception &error) {
          PostMainWindowNotice(error.what());
        }
      }
      return;
    }
    if (m->what == Listi::kAutomaticHistorySettings) {
      if (Listi::LaunchHistoryHelper(true) != B_OK)
        PostMainWindowNotice(B_TRANSLATE("Could not open automatic history. Install the complete Listi package."));
      return;
    }
    if (m->what == Listi::kAlbumPanel || m->what == Listi::kFilmBrowser || m->what == Listi::kFolderPlay || m->what == Listi::kAudiobooksView ||
        m->what == Listi::kPodcastsView) {
      if (PromptBlocksCommand()) return;
      const bool fromPane = m->what == Listi::kAlbumPanel && m->HasInt32("mediaPane");
      const int side = fromPane ? m->GetInt32("mediaPane",-1) : split->Source();
      if (side < 0 || side > 1) return;
      const auto &pane = *panes[side];
      if (split->Panel(side).Current() == PanelPage::Files && pane.LocationValid() &&
          !pane.IsSearchList() && pane.Path()[0] == '/') {
        if (m->what == Listi::kAlbumPanel) {
          if (pane.IsScanning() || Listi::IsVirtual(pane.Path())) return;
          if ((fromPane || m->HasString("path")) && !SameMediaFolder(pane, *m)) return;
          if (fromPane && !split->ActivateFiles(side)) return;
          split->Panel(side).OpenAlbum(folderPlayer);
          split->RefreshPanels();
          split->Panel(side).FocusCurrent();
        } else if (m->what == Listi::kFilmBrowser) {
          Listi::OpenFilmBrowser(pane.Path(), side);
        } else if (m->what == Listi::kFolderPlay) {
          if (prefs.embeddedPlayback && Listi::PlaybackAvailable())
            Listi::PlayFolder(folderPlayer, pane.Path(), pane.DisplayedRows(), pane.SelectedPath(),
                              &split->Panel(1 - side));
          else
            PostMainWindowNotice("Enable embedded playback to play a folder.");
        } else
          Listi::OpenSpokenWindow(pane.Path(), m->what == Listi::kPodcastsView);
      }
      return;
    }
    if (m->what == Listi::kOrganizeMedia) {
      if (PromptBlocksCommand()) return;
      const int side = m->GetInt32("mediaPane", split->Source());
      if (side < 0 || side > 1) return;
      const auto& pane = *panes[side];
      if (split->Panel(side).Current() != PanelPage::Files || !pane.LocationValid() ||
          pane.IsScanning() || pane.IsSearchList() || pane.Path()[0] != '/') return;
      try {
        const auto [dev,ino] = pane.FolderIdentity();
        auto scope = Listi::OrganizeScope::All;
        if (m->HasString("type")) {
          if (!SameMediaFolder(pane, *m)) {
            PostMainWindowNotice(B_TRANSLATE("The selected folder changed. Open its organizer again."));
            return;
          }
          std::string type = m->GetString("type", "");
          if (type == "Movies") scope = Listi::OrganizeScope::Movies;
          else if (type == "Series") scope = Listi::OrganizeScope::Series;
          else return;
        }
        Listi::OpenMediaOrganizer(pane.Path(), dev, ino, scope);
      } catch (const std::exception& error) { PostMainWindowNotice(error.what()); }
      return;
    }
    if (m->what == Listi::kDownloadSubtitles) {
      if (PromptBlocksCommand()) return;
      const auto side = split->Source();
      const auto& pane = *panes[side];
      const auto video = pane.SelectedPath();
      if (split->Panel(side).Current() != PanelPage::Files || !pane.LocationValid() ||
          pane.IsScanning() || pane.IsSearchList() || pane.Path()[0] != '/' || video.empty() ||
          !pane.SelectedFolder().empty()) {
        PostMainWindowNotice(B_TRANSLATE("Select one local video."));
        return;
      }
      const auto [dev, ino] = pane.FolderIdentity();
      try {
        const auto ids = pane.SelectedLocalIdentities(1);
        const auto selected = ids.find(video);
        if (selected == ids.end()) { PostMainWindowNotice(B_TRANSLATE("Refresh and select the video again.")); return; }
        Listi::OpenSubtitleDownloadWindow(pane.Path(), dev, ino, video, selected->second.device,
                                         selected->second.inode);
      } catch (const std::exception& e) { PostMainWindowNotice(e.what()); }
      return;
    }
    if (m->what == Listi::kInspectMediaFolder || m->what == Listi::kDismissMediaFolderHint) {
      if (PromptBlocksCommand()) return;
      const int side = split->Source();
      const auto &pane = *panes[side];
      const auto [device, node] = pane.FolderIdentity();
      const bool hintAction = m->what == Listi::kDismissMediaFolderHint || m->HasInt64("hintScan");
      if (hintAction && (m->GetInt32("hintPane", -1) != side ||
          !prefs.showMediaFolderHints || pane.MediaHintRevision() < 0 ||
          m->GetInt64("hintScan", -1) != pane.MediaHintRevision() ||
          prefs.MediaHintDismissed(pane.Path(), node)))
        return;
      if (split->Panel(side).Current() == PanelPage::Files && pane.LocationValid() &&
          !pane.IsScanning() && !pane.IsSearchList() && pane.Path()[0] == '/' &&
          device >= 0 && node >= 0) {
        if (m->what == Listi::kDismissMediaFolderHint) {
          BMessage delta(kSharedPreferences);
          delta.AddString("dismissMediaHint", Preferences::MediaHintKey(pane.Path(), node).c_str());
          delta.AddMessenger("origin", BMessenger(this));
          if (be_app->PostMessage(&delta) == B_OK) prefs.ApplyShared(delta);
          else PostMainWindowNotice(B_TRANSLATE("Could not save the dismissed folder hint."));
        } else
          Listi::OpenMediaFolderKindWindow(this, pane.Path(), device, node, side);
      }
      return;
    }
    if (m->what == kFileBoard) {
      if (PromptBlocksCommand()) return;
      const int side = split->Source();
      const auto &pane = *panes[side];
      if (split->Panel(side).Current() != PanelPage::Files || !pane.LocationValid() ||
          pane.IsSearchList() || pane.Path()[0] != '/') {
        PostMainWindowNotice(B_TRANSLATE("Open a local BFS folder to use the file board."));
        return;
      }
      try {
        Listi::OpenFileBoard(pane.Path());
      } catch (const std::exception &error) {
        PostMainWindowNotice(error.what());
      }
      return;
    }
    if (m->what == Listi::kOpenSavedFolderHistory) {
      if (!PromptBlocksCommand()) Listi::OpenSavedFolderHistory();
      return;
    }
    if (m->what == Listi::kFolderHistory || m->what == Listi::kPreviewHistory) {
      int side = m->GetInt32("pane", split->Source());
      if (PromptBlocksCommand() || !split->ActivateFiles(side)) return;
      const auto &pane = *panes[side];
      if (!pane.LocationValid() || pane.IsSearchList() || pane.Path()[0] != '/')
        PostMainWindowNotice(B_TRANSLATE("Open a local folder before using folder history."));
      else if (m->what == Listi::kFolderHistory)
        Listi::OpenFolderHistory(pane.Path());
      else if (!prefs.SinglePane() && !split->QuickView() && split->Panel(1 - side).OpenHistory(pane.Path()))
        split->RefreshPanels();
      else PostMainWindowNotice(B_TRANSLATE("Open a second file panel to preview history here."));
      return;
    }
    if (m->what == Listi::kOpenDecisions) {
      decisions = Listi::OpenWindowOverview(*this, decisions, Listi::WindowOverviewMode::Decisions);
      return;
    }
    if (m->what == Listi::kAttendDecision) {
      auto request = m->GetInt64("request", 0);
      if (request && request == queue.PendingDecision()) {
        if (!backgroundCopyClose.Backgrounded()) RaiseWindow();
        queue.ShowDecision(request);
      }
      return;
    }
    if (m->what == Listi::kOpenLiveJobs) {
      liveJobs = Listi::OpenWindowOverview(*this, liveJobs, Listi::WindowOverviewMode::LiveJobs);
      return;
    }
    if (m->what == Listi::kAttendLiveJob) {
      if (!m->IsSourceRemote() && m->GetInt64("owner", 0) == WindowId()) {
        PresentQueueEvents();
        if (queue.SelectLiveVolumeJob(m->GetInt64("operation", 0))) {
          if (!backgroundCopyClose.Backgrounded()) RaiseWindow();
          queue.Show();
        }
      }
      return;
    }
    if (m->what == Listi::kOpenWindowOverview) {
      overview = Listi::OpenWindowOverview(*this, overview);
      return;
    }
    if (m->what == Listi::kOpenShelfCollectionTab) {
      if (PromptBlocksCommand()) return;
      try {
        const auto store = Listi::ShelfCollections::SettingsFile();
        const auto saved = Listi::ShelfCollections::Load(store);
        const auto *collection = saved.Find(m->GetString("collection", ""));
        if (!collection)
          throw std::runtime_error("That saved collection no longer exists.");
        if (split->Panel(split->Source()).OpenCollection(*collection, store)) {
          RefreshMenuCommands();
          RaiseWindow();
          split->RefreshPanels();
          split->Focus();
        }
      } catch (const std::exception &e) {
        PostMainWindowNotice(e.what());
      }
      return;
    }
    if (m->what == kExternalTab) {
      int side = split->Source();
      const char *path = m->GetString("path", "");
      if (!*path) return;
      if (!split->ActivateFiles(side)) {
        if (!openBrowser || !openBrowser({path, {}, {}}))
          queue.ErrorInfo(B_TRANSLATE("Could not open folder."));
        return;
      }
      split->Panel(side).FolderBar().OpenDirectory(path);
      RefreshTerminalTabLabel(side);
      if (backgroundCopyClose.Backgrounded()) {
        RaiseWindow();
      } else {
        if (IsMinimized()) Minimize(false);
        Activate();
      }
      split->Focus();
      return;
    }
    if (m->what == Listi::kShowLayoutGuide) {
      guide = Listi::OpenLayoutIntroduction(*this, guide, prefs,
                                           m->GetBool("firstRun", false));
      return;
    }
    if (m->what == Listi::kGuideChoice) {
      const int32 value = m->GetInt32("workspace", -1);
      if (value < 0 || value > 3) {
        if (m->GetBool("firstRun", false)) Save();
        return;
      }
      if (!split->PrepareLayoutChange()) return;
      prefs.workspace = Workspace(value);
      prefs.singlePane = split->Source();
      const int32 sidebar = m->GetInt32("sidebarChoice", 0);
      if (sidebar >= 1 && sidebar <= 3) {
        const SidebarMode modes[] = {SidebarMode::Hidden, SidebarMode::FolderTree,
                                     SidebarMode::Shelf};
        for (int i = 0; i < 2; ++i)
          prefs.SetSidebar(i, modes[sidebar - 1]);
      }
      if (!prefs.SinglePane()) {
        prefs.SetPreview(m->GetBool("preview", prefs.Preview()));
        prefs.command = m->GetBool("command", prefs.command);
        if (m->GetBool("buttons", prefs.ActionButtonsVisible()) != prefs.ActionButtonsVisible())
          (prefs.IsSmidja() ? prefs.smidjaButtons : prefs.tviskiptButtons) =
              m->GetBool("buttons", false);
      }
      Preferences before = prefs;
      prefs.ApplyShared(*m);
      if (prefs.folderOpening != before.folderOpening) {
        BMessage delta = prefs.SharedChanges(&before);
        be_app->PostMessage(&delta);
      }
      ApplyWorkspace();
      Save();
      return;
    }
    if (m->what == Listi::kFlatContext) {
      const int pane = m->GetInt32("pane", -1);
      if (pane >= 0 && pane < 2 && split->Panel(pane).Current() == PanelPage::Flat) {
        auto *view = split->Panel(pane).Page(PanelPage::Flat);
        split->FollowFocus(view);
        if (split->Source() == pane)
          view->MessageReceived(m);
      }
      return;
    }
    try {
      Listi::Job job;
      if (HandleCopyFolder(*m, job)) {
        if (job.checkDestinationWindow)
          queue.Enqueue(job);
        return;
      }
    } catch (const std::exception &error) {
      PostMainWindowNotice(error.what());
      return;
    }
    const int source = split->Source();
    if (m->what == kCopyToWindow) {
      if (PromptBlocksCommand())
        return;
      try {
        auto &panel = split->Panel(source);
        Listi::Job job;
        if (panel.Current() == PanelPage::Flat)
          job = Listi::FlatSelection(*panel.Page(PanelPage::Flat));
        else if (panel.Current() == PanelPage::Files) {
          job.sources = panes[source]->Selected();
          job.expectedSources = panes[source]->SelectedLocalIdentities();
        }
        if (job.sources.empty())
          throw std::runtime_error("Select one or more local entries first.");
        for (const auto &path : job.sources)
          if (path.empty() || path.front() != '/' || Listi::IsVirtual(path))
            throw std::runtime_error("Copy to window supports local entries only.");
        job.action = Listi::Action::Copy;
        PickCopyFolder(std::move(job));
      } catch (const std::exception &error) {
        PostMainWindowNotice(error.what());
      }
      return;
    }
    if (Listi::HandleWindowScript(*m, prefs.workspace, *panes[source],
                                  *panes[1 - source], queue,
                                  split->Panel(source).Current() == PanelPage::Files,
                                  !prefs.SinglePane() && split->Panel(1 - source).Current() == PanelPage::Files))
      return;
    if (!split->AllowsCommand(m->what)) {
      queue.ErrorInfo(B_TRANSLATE("Switch to Files in the affected panel before using this command."));
      return;
    }
    // The last completed scan can explicitly invalidate the location, e.g.
    // after USB removal. Do not synchronously probe that stale mount on retry.
    const bool panelTransfer = m->what == kCheckCopy || m->what == kDeferCopy || m->what == kCopy || m->what == kMove;
    const bool writesHere = m->what == kClipboardPaste || m->what == kClipboardSaveText ||
                           m->what == kClipboardSaveImage || m->what == kMkdir || m->what == kNewFile;
    const Pane &destination = *panes[panelTransfer ? 1 - source : source];
    const bool needsOtherFolder = panelTransfer || m->what == kCreateLink ||
        m->what == kCreateArchive || m->what == kExtractArchive || m->what == kCompareFolders;
    const bool needsCurrentFolder = writesHere || m->what == kReviewBeforeMove || m->what == kBulkRename || m->what == kCorrectBulkRename ||
        m->what == kRename || m->what == kCompareFolders ||
        m->what == kCommand || m->what == Listi::kTerminalWindow;
    if ((needsOtherFolder && panes[prefs.SinglePane() ? source : 1 - source]->IsSearchList()) ||
        (needsCurrentFolder && panes[source]->IsSearchList())) {
      queue.ErrorInfo(B_TRANSLATE("Choose a real folder for this action, not a search list."));
      return;
    }
    if ((needsOtherFolder && Listi::InterruptedVolumes().Contains(
                          panes[prefs.SinglePane() ? source : 1 - source]->Path())) ||
        (needsCurrentFolder && Listi::InterruptedVolumes().Contains(panes[source]->Path()))) {
      queue.ErrorInfo(Listi::kUnavailableVolumeText);
      return;
    }
    if ((panelTransfer || writesHere) && !destination.LocationValid() &&
        !destination.IsScanning()) {
      queue.ErrorInfo(B_TRANSLATE("Choose an available destination folder, or reconnect the disk and reload."));
      return;
    }
    auto &panel = split->Panel(source);
    if (m->what == kRefresh)
      ReadHistoryConfig();
    if (panel.Current() == PanelPage::Flat) {
      auto *flat = panel.Page(PanelPage::Flat);
      switch (m->what) {
      case kCopy:
      case kMove:
        if (!PromptBlocksCommand()) {
          try {
            if (prefs.SinglePane())
              throw std::runtime_error("Use Copy or Cut, then navigate and Paste.");
            auto job = Listi::FlatSelection(*flat);
            job.action = m->what == kCopy ? Listi::Action::Copy : Listi::Action::Move;
            destination.BindTransferDestination(job);
            fileOperations.SubmitTransfer(std::move(job));
          } catch (const std::exception &e) {
            PostMainWindowNotice(e.what());
          }
        }
        return;
      case kOpenSystem: case kClipboardCopy: case kClipboardCut: case kCopyPaths:
      case kAll: case kNone: case kInvert: case Listi::kAddToShelf:
        flat->MessageReceived(m);
        return;
      }
    }
    auto &pane = *panes[source];
    if (fileOperations.Handle(*m, pane, *panes[1 - source], prefs.SinglePane()) ||
        fileDrop.Handle(*m) || terminalDock->ApplyPlacement(*m) ||
        shelf.Handle(*m, pane, queue) || split->HandlePanelCommand(m) ||
        HandleNavigation(m) || HandleWorkspace(m) ||
        (panel.Current() == PanelPage::Files && pane.HandleSelectionCommand(*m, *actionArea, queue)) ||
        pane.HandleOpenCommand(m->what, prefs.editor,
                               [this](const std::string &path) { OpenSelectionPreview(path); }))
      return;
    switch (m->what) {
    case kInlineNotice:
      queue.ErrorInfo(m->GetString("error", B_TRANSLATE("Operation failed")),
                      m->GetString("caption", nullptr));
      break;
    case kInlineClosed:
      if (!actionArea->Pending()) {
        if (clipboard.ArchivePromptPending())
          CloseAction();
        else
          clipboard.CancelPrompt();
      }
      toolbar.Refresh(actionArea->Pending());
      if (!actionArea->Pending() && !terminalDock->HasFocus())
        split->Focus();
      break;
    case kInlineCancel:
      if (!actionArea->Pending() && split->CloseSelectionView()) break;
      if (pane.CancelSelectionGesture())
        break;
      if (actionArea->Pending())
        CloseAction();
      else if (!split->DismissPanelTool()) {
        if (split->QuickView())
          SetQuickView(false);
        else
          queue.Collapse();
      }
      break;
    case kContextMenu: {
      const int32 owner = m->GetInt32("pane", -1);
      if (!split->ActivateFiles(owner))
        break;
      try {
        auto result = Listi::RunPaneContextMenu(
            *m, *panes[owner], *panes[1 - owner], owner,
            prefs.SinglePane(),
            !prefs.SinglePane() &&
                split->Panel(1 - owner).Current() == PanelPage::Files,
            prefs.folderViews.count(panes[owner]->Path()),
            savedNavigation.Places(), savedNavigation.CanEditPlaces());
        // Keep dispatch synchronous so a queued activation cannot redirect it.
        if (result.conversion) {
          queue.Enqueue(std::move(*result.conversion));
        } else if (result.command.what == Listi::kAddToShelf) {
          shelf.Add(*panes[owner], result.shelfSources);
          if (result.command.GetBool(Listi::kMouseCommand, false)) HintMouseCommand(result.command.what);
        } else if (result.command.what == kRefresh) {
          if (result.command.GetBool(Listi::kMouseCommand, false)) HintMouseCommand(kRefresh);
          panes[owner]->Reload();
          ReadHistoryConfig();
        } else if (result.command.what)
          MessageReceived(&result.command);
      } catch (const std::exception &e) {
        PostMainWindowNotice(e.what());
      }
      break;
    }
    case 'apfg':
      Listi::ForgetArchivePasswords();
      break;
    case kCreateChecksumManifest:
    case kCreateSfvManifest:
    case kVerifySfvManifest:
    case kVerifyChecksumManifest:
    case kSplitFile:
    case kCombineParts:
      try {
        Listi::ShowChecksumManifest(pane, m->what);
      } catch (const std::exception &error) {
        queue.ErrorInfo(error.what());
      }
      break;
    case kExportFileList:
      if (pane.IsSearchList() && !pane.LocationValid())
        queue.ErrorInfo(B_TRANSLATE("Wait for a complete search result before exporting."));
      else
        Listi::ShowFileListExport(pane);
      break;
    case kResumeArchiveEdits:
      ResumeArchiveEditors(prefs.editor.String());
      break;
    case kClipboardSaveText:
    case kClipboardSaveImage:
    case kClipboardCopy:
    case kClipboardCut:
    case kClipboardPaste:
    case kCopyPaths:
      clipboard.Begin(m->what, pane);
      break;
    case Listi::kClipboardFileAccepted: {
      const char *name = m->GetString("name", "");
      if (auto folder = clipboard.SaveFile(name)) {
        const auto status = std::string(B_TRANSLATE("Saved ")) + name;
        for (auto *pane : panes) {
          if (pane->Path() == *folder) {
            pane->Reload();
            pane->ShowStatus(status.c_str());
          }
        }
      }
      break;
    }
    case kFileProgress:
      if (m->GetInt32("state", 0) == 3 &&
          queue.ErrorDismissed(m->GetInt64("operation", 0), m->GetString("path", "")))
        break;
      if (m->GetInt32("state", 0) == 3)
        queue.PresentEvent(*m);
      [[fallthrough]];
    case kOperationErrorDismissed:
      for (auto p : panes)
        p->MessageReceived(m);
      break;
    case kVolumeUnavailable:
      for (auto *pane : panes)
        pane->MessageReceived(m);
      split->UpdatePreviews();
      break;
    case kQueueWake:
      {
        std::string label;
        const auto request = queue.PendingDecision(&label);
        SetPendingDecision(request, label);
      }
      if (shortcutHintUntil && system_time() >= shortcutHintUntil) HideShortcutHint();
      PresentQueueEvents();
      break;
    case kPreviewProjectTemplate:
      if (panel.Current() == PanelPage::Files && pane.LocationValid() && !pane.IsScanning() && !pane.IsSearchList() && pane.Path()[0] == '/' && pane.FolderIdentity().second >= 0) {
        const auto text = pane.ExportModel().PreviewProjectTemplate(pane.Path());
        (new BAlert("Project template preview", text.c_str(), B_TRANSLATE("Close")))->Go(nullptr);
      }
      break;
    case kPeekFolder:
      if (panel.Current() == PanelPage::Files) Listi::PeekSelectedFolder(*this, pane);
      break;
    case kPhotoCalendar:
    case kPhotoCalendarRecursive:
      if (panel.Current() == PanelPage::Files && pane.LocationValid() && !pane.IsSearchList() && pane.Path()[0] == '/')
        Listi::OpenPhotoCalendar(this, pane.Path(), m->what == kPhotoCalendarRecursive);
      break;
    case kShowJobs:
      queue.Show();
      break;
    case kReviewSavedJobs:
      queue.Show(true);
      break;
    case kReviewRecovery:
      if (queue.Busy())
        queue.ErrorInfo(B_TRANSLATE("Wait for the active operation before reviewing recovery records."));
      else
        Listi::OpenRecoveryReview(Frame());
      break;
    case Listi::kFindDuplicates:
      if (panel.Current() != PanelPage::Collection) Listi::OpenDuplicateReview(panes[source]->Path());
      break;
    case kCompareFolders:
      OpenPanelFolderCompare(panes[0]->Path(), panes[1]->Path(),
                             panes[0]->BeginComparison(*panes[1]), panes[1]->BeginComparison(*panes[0]));
      break;
    case kInspectFilePair:
      if (!PromptBlocksCommand()) {
        try {
          if (auto pair = Listi::SelectedPairForInspection(*panes[source]))
            Listi::OpenSelectedFileInspection(std::move(*pair));
          else
            queue.ErrorInfo(B_TRANSLATE("Select exactly two local regular files in the active panel."));
        } catch (const std::exception &error) {
          queue.ErrorInfo(error.what());
        }
      }
      break;
    case kOpenPaths:
      m->AddMessenger("origin", BMessenger(this));
      m->AddInt64("openRequest", ++openRequest);
      service.SendMessage(m);
      break;
    case kOpenGuidance:
      queue.OpenGuidance(m->GetString("text", ""),
                         m->GetInt64("openRequest", 0),
                         m->GetString("caption", nullptr));
      break;
    case kTerminal:
    case Listi::kLeftCLI:
    case Listi::kRightCLI:
    case Listi::kShowFloatingTerminal: {
      const int lister = m->what == Listi::kLeftCLI    ? 0
                         : m->what == Listi::kRightCLI ? 1
                         : m->GetInt32("terminal lister", source);
      if (lister < 0 || lister > 1)
        break;
      if (split->Panel(lister).Current() == PanelPage::Album ||
          split->Panel(lister).Current() == PanelPage::Media ||
          split->Panel(lister).Current() == PanelPage::History ||
          split->Panel(lister).Current() == PanelPage::Collection || panes[lister]->IsSearchList()) {
        PostMainWindowNotice(B_TRANSLATE("Open a local folder before starting a terminal."));
        break;
      }
      const auto &tabs = split->Panel(lister).FolderBar();
      if (auto prompt = terminalDock->Open(*m, lister, panes[lister]->Path(),
                                           tabs.ActiveId(), tabs.DescribeTab(tabs.ActiveId())))
        AskInline(prompt->text.String(), B_TRANSLATE("Start new CLI"), prompt->accepted);
      break;
    }
    case Listi::kCloseTerminal:
      if (terminalDock->Close(m->GetInt64("terminal placement", -1))) {
        Activate();
        if (!terminalDock->HasFocus())
          split->Focus();
      }
      break;
    case Listi::kTerminalWindow:
    case kCommand: {
      if (panel.Current() == PanelPage::Album || panel.Current() == PanelPage::Media ||
          panel.Current() == PanelPage::History || panel.Current() == PanelPage::Collection ||
          !strcmp(pane.Path(), "@disks") ||
          Listi::IsVirtual(pane.Path())) {
        PostMainWindowNotice(B_TRANSLATE("Open a local folder first."));
        break;
      }
      BMessage launch(kOpenPaths);
      launch.AddMessenger("origin", BMessenger(this));
      launch.AddString("path", pane.Path());
      launch.AddString("mode", m->what == Listi::kTerminalWindow ? "terminal"
                                                               : "command");
      launch.AddString("command", toolbar.CommandText());
      launch.AddString("application", prefs.terminal);
      if (service.SendMessage(&launch) != B_OK)
        PostMainWindowNotice("Could not send the external terminal request.");
      break;
    }
    case kNetwork:
      if (!actionArea->Connect(BMessenger(&pane)))
        queue.ErrorInfo(B_TRANSLATE("Finish or cancel the open question first."));
      break;
    default:
      BWindow::MessageReceived(m);
      break;
    }
  }
};
} // namespace

BWindow *CreateMainWindow(const Preferences &prefs, BMessenger service,
                          const Listi::SavedPlaces &places, bool placesWritable,
                          const Listi::SavedSearches &searches, bool searchesWritable, BrowserRequest request, BrowserOpener open) {
  auto layout = prefs;
  if (request.workingSet) {
    layout.WorkspaceLayout::Load(*request.workingSet);
    bool visible;
    if (!layout.SinglePane() && request.workingSet->FindBool("visibleButtons", &visible) == B_OK)
      (layout.IsSmidja() ? layout.smidjaButtons : layout.tviskiptButtons) = visible;
  }
  if (request.detached) {
    layout.workspace = Workspace::einn;
    layout.singlePane = 0;
  }
  return new MainWindow(layout, service, places, placesWritable,
                        searches, searchesWritable, std::move(request), std::move(open));
}

bool CheckBrowserQuitBlockers(BWindow *window) {
  auto *browser = dynamic_cast<MainWindow *>(window);
  return !browser || browser->CheckQuitBlockers();
}

bool BrowserHasCLIs(BWindow *window) {
  auto *browser = dynamic_cast<MainWindow *>(window);
  return browser && browser->HasCLIs();
}

bool CloseBrowserCLIs(BWindow *window) {
  auto *browser = dynamic_cast<MainWindow *>(window);
  return !browser || browser->CloseCLIs();
}

void SuspendBrowserOperationsWindow(BWindow *window, bool suspend) {
  if (auto *browser = dynamic_cast<MainWindow *>(window))
    browser->SuspendOperationsWindow(suspend);
}
