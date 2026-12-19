// SPDX-License-Identifier: MIT
#pragma once
#include "Common.h"
#include "CompareGhosts.h"
#include "IconCache.h"
#include "MediaFolderKind.h"
#include "PaneModel.h"
#include "PaneFolderTotals.h"
#include "ScanRows.h"
#include "PaneNavigationState.h"
#include "QuickNameFilter.h"
#include "SavedPlaces.h"
#include "FileSearch.h"
#include <Button.h>
#include <Looper.h>
#include <StringView.h>
#include <TextControl.h>
#include <View.h>
#include <functional>
#include <optional>
class FileDetails;
class FileGrid;
class ImagePreview;
class InlineAction;
class OperationQueue;
class PaneSidebar;
class MillerColumns;
class WrappedLabel;
class BCardView;
class BGroupView;
class BSplitView;
class BMenuField;
class BMenu;
namespace Listi {
class ReadWorker;
class Shelf;
class FolderReadmeHeader;
class MediaFolderHintStrip;
class ComparisonMissingRows;
inline constexpr uint32 kApplyPattern = 'spap';
}
class BMessageRunner;
class Pane : public BView {
public:
  Pane(int32 id, const Preferences &, std::shared_ptr<Listi::Shelf> = {});
  ~Pane();
  void AttachedToWindow() override;
  void Draw(BRect) override;
  void MessageReceived(BMessage *) override;
  void Navigate(const char *path);
  void NavigateVerifiedFolder(const std::string &path, const Listi::VisitPosition::Identity &id);
  void NavigateFromColumn(const std::string &folder,
                          const std::string &selection = {},
                          bool invoke = false, bool context = false,
                          BPoint at = {}, const PaneEntry *clicked = nullptr,
                          const std::string &archiveVersion = {});
  Listi::PaneNavigationState CaptureNavigation();
  void RestoreNavigation(const Listi::PaneNavigationState &,
                         const Listi::VisitPosition::Identity *expected = nullptr);
  bool IsSearchList() const { return queries.count(path.String()) != 0; }
  std::string LocationLabel() const;
  const char *SearchRoot() const {
    auto query = queries.find(path.String());
    return query == queries.end() ? path.String() : query->second.request.root.c_str();
  }
  void Reload();
  Listi::GhostPublisher BeginComparison(Pane &other);
  void ForgetGitHub();
  void ClearStaleComparison();
  void SetPlaces(const Listi::SavedPlaces &, bool writable);
  void SetSource(bool);
  bool IsSource() const { return active; }
  void Apply(const Preferences &);
  void SetWorkspace(const Preferences &);
  void Select(int mode);
  bool HandleSelectionCommand(const BMessage &, InlineAction &,
                              OperationQueue &);
  bool BindFilterSelection(BMessage &) const;
  bool CanSelectDngFamily() const;
  bool CanRestorePreviousSelection() const;
  void RestorePreviousSelection();
  bool HandleOpenCommand(uint32, const BString &editor,
                         const std::function<void(const std::string &)> &openPreview);
  int64 SelectionRevision() const {
    return locationValid && !scanning ? selectionRevision : -1;
  }
  size_t MatchPattern(const char *pattern, bool apply);
  std::string SelectedFileType() const { return entries.FocusedFileType(); }
  std::vector<std::string> Selected() const;
  const PaneEntry *SelectedDisk() const;
  void ChangeDiskMount(const PaneEntry &disk, uint32 action);
  std::map<std::string, Listi::NodeIdentity> SelectedLocalIdentities(size_t limit = SIZE_MAX) const {
    return entries.SelectedLocalIdentities(limit);
  }
  std::string SelectedFolder() const {
    const auto *entry = entries.OnlySelected();
    return entry && entry->directory ? entry->path : "";
  }
  std::string SelectedPath() const {
    const auto *entry = entries.OnlySelected();
    return entry && !entry->unmountedDisk ? entry->path : "";
  }
  std::vector<std::string> RecentFolders() const;
  const char *Path() const { return path.String(); }
  std::vector<PaneEntry *> DisplayedRows() const;
  const SelectionSummary &LastSelectionSummary() const { return lastSummary; }
  const PaneModel &ExportModel() const { return entries; }
  void BindTransferDestination(Listi::Job &) const;
  bool CancelSelectionGesture();
  BPoint ScrollPosition();
  void RestoreScroll(BPoint);
  void FocusList();
  bool FileListContains(const BView *view) const;
  void ToggleTreeFocus();
  void FocusFilter();
  void Activate();
  bool IsEinn() const { return einn; }
  int64 NavigationIntent() const { return navigationIntent; }
  bool IsScanning() const { return scanning; }
  void SendSelection(bool gesture = false);
  void ContextMenu(const std::string &entry, BPoint screen);
  void SetHistoryHint(bool visible, bool enabled, int32 versions);
  bool HasHistoryHint() const;
  void ShowMediaHint(bool allowed);
  int64 MediaHintRevision() const;
  void ShowStatus(const char *text) { SetStatus(text); }
  // Stays through refreshes of the folder until its summary or location changes.
  void ShowNotice(const char *text);
  void RequestVisibleIcon(PaneEntry &);
  PaneSort Sorting();
  void Sort(PaneSort);
  void ShowMusicColumns();
  int64 ColumnPresetRevision(uint32 preset) const;
  uint32 ActiveColumnPreset() const { return activePreset; }
  int32 CurrentView() const { return mode; }
  bool GroupedByType() const { return groupByType; }
  int32 PaneOverride() const {
    return prefs.HasPaneMode(id) ? prefs.PaneMode(id) : -1;
  }
  bool CanToggleTree() const;
  bool SidebarCanBeRestored() const;
  Listi::VisitPosition::Identity FolderIdentity() const { return folderIdentity; }
  bool LocationValid() const { return locationValid; }
  void RefreshShelf();
  SidebarMode Sidebar() const { return prefs.Sidebar(id); }
  void RememberChangedSort();
  void CalculateFolderTotals(const struct stat &folder);
  FolderView CaptureFolderLayout();
  void ApplyFolderLayout(const FolderView &view);
  void SetNamedFolderLayouts(const FolderViews &layouts);
  void SetFolderViews(const FolderViews &views) {
    prefs.folderViews = views;
  }

private:
  int32 id;
  Preferences prefs;
  BString path = "/boot/home";
  PaneModel entries;
  SelectionSummary lastSummary;
  struct SelectionHistory {
    using Identity = Listi::VisitPosition::Identity;
    Identity folder{-1, -1};
    std::map<std::string, Identity> current, previous;
  } selectionHistory;
  void RememberSelection();
  int64 navigationIntent = 0, selectionRevision = 0;
  void SelectByPattern(const BMessage &, InlineAction &, OperationQueue &);
  const PaneEntry *SelectedFamilyImage() const;
  void SelectDngFamily();
  std::vector<std::string> attributeColumns;
  // Unremembered visits share these session defaults. Remembering a visit
  // promotes its current choices to that folder instead.
  std::vector<std::string> paneColumns;
  bool paneAttributeDetails = false;
  bool groupByType = false;
  void LoadFolderColumns(const FolderView *);
  std::string visitSortAttribute;
  std::vector<std::string> CustomColumns() const;
  std::string AttributeForSort(PaneSort) const;
  PaneSort ResolveSort(PaneSort, const std::string &) const;
  bool SavePrimarySort(FolderView &);
  bool attributeDetails = false;
  bool folderHasStoredBoardStatus = false;
  uint32 suggestedPreset = 0, activePreset = 0; // View command IDs, zero for none.
  void ConfigureDetails(BMessage *scan = nullptr);
  IconCache icons;
  Listi::ReadWorker *iconReader = nullptr;
  std::map<std::string, PaneEntry *> pendingIcons;
  FileDetails *list;
  FileGrid *grid;
  MillerColumns *columns;
  PaneSidebar *sidebar;
  bool einn = false;
  BCardView *cards;
  Listi::FolderReadmeHeader *readme;
  Listi::MediaFolderHintStrip *mediaHint;
  Listi::MediaFolderKind suggestedMediaKind = Listi::MediaFolderKind::None;
  Listi::ComparisonMissingRows *missing;
  std::shared_ptr<Listi::GhostFeed> ghostFeed = std::make_shared<Listi::GhostFeed>();
  void RequestMissingRows();
  std::shared_ptr<Listi::FtpSourceView> ftpSourceView;
  BGroupView *header, *filterRow;
  BSplitView *content;
  bool chromeVisible = true;
  bool treeOnRight = false, filterAtBottom = false;
  float contentSplitterSize = 0;
  BMenuField *display;
  BMenu *namedLayouts;
  PaneSort paneSortOnEntry;
  std::string paneAttributeOnEntry;
  int32 mode = 0;
  void SetDisplayMode(int32, bool appendedDetails = false);
  int32 LocationMode() const;
  void PublishDisplay(bool folder = false, bool forget = false);
  bool locationValid = false;
  BTextControl *edit;
  BButton *back, *forward, *historyButton, *mediaMode;
  bool historyEnabled = false;
  int32 historyVersions = -1;
  Listi::NavigationHistory history;
  std::map<std::string, Listi::SavedSearch> queries;
  std::optional<Listi::PaneNavigationState> restoring;
  int workingSetView = -1;
  int restoredView = -1;
  Listi::ReadWorker *queryWorker = nullptr;
  std::shared_ptr<std::atomic<int64>> queryFailure = std::make_shared<std::atomic<int64>>(-1);
  int64 queryRevision = 0;
  bool hasQuerySnapshot = false;
  std::vector<std::unique_ptr<PaneEntry>> queryRows;
  void OpenSearchList(const Listi::SavedSearch &);
  bool HandleQueryReply(BMessage &);
  PaneEntry *ScrollRow(const std::string *, float &);
  Listi::VisitPosition CaptureVisit(
      size_t selectionLimit = Listi::VisitPosition::SelectionLimit);
  void RestoreVisit();
  std::optional<Listi::VisitPosition> pendingVisit;
  Listi::VisitPosition::Identity folderIdentity{-1, -1};

  void StartNavigation(const std::string &, int target = -1,
                       bool trash = false, bool restore = false, bool refresh = false,
                       int64 connectionAttempt = 0, bool showMusic = false,
                       const Listi::VisitPosition::Identity *expected = nullptr);
  void UpdateNavigation();
  BTextControl *filter;
  BMenuField *filterMode;
  Listi::QuickNameFilterState nameFilter;
  BButton *clearFilter, *clearEmptyFilter;
  WrappedLabel *status;
  bool navigationFailed = false;
  std::string notice, noticeSummary;
  void SetFilterEmptyState(bool noMatches);
  void SetStatus(const char *);
  void SetNavigationError(const char *);
  void RejectAddress(const char *);
  void UpdateActivityAppearance();
  void InvalidateActivityBorder();
  std::unique_ptr<BMessageRunner> activityTimer;
  int64 activitySerial = 0;
  bigtime_t activityStarted = 0;
  int activitySteps = 0;
  float activityLevel = 0, activityFrom = 0;
  bool active = false;
  struct Transfer {
    float fraction = 0;
    int32 state = 0;
    std::string error;
    int64 expires = 0, operation = 0;
  };
  std::unique_ptr<BMessageRunner> progressTimer;
  std::map<std::string, Transfer> transfers;
  Listi::ReadWorker *scanner = nullptr, *totalsReader = nullptr;
  std::shared_ptr<FolderTotalsScan> totalsScan;
  int64 totalsRequest = 0;
  void ClearFolderTotals();
  void StopFolderTotalsReader();
  void FolderTotalsReady(int64 request);
  void StartDirectoryReader();
  void AfterInterruptedCopy();
  bool mediaReadSuspended = false;
  std::shared_ptr<class DirectoryWatch> directoryWatch;
  std::shared_ptr<struct DirectoryScanDelivery> scanDelivery;
  std::unique_ptr<BMessageRunner> scanTimer;
  std::unique_ptr<BMessageRunner> directoryRefreshTimer;
  bigtime_t lastAutomaticRefresh = 0;
  bigtime_t automaticRefreshInterval = 0;
  bool directoryRefreshPending = false;
  void ScheduleDirectoryRefresh();
  std::shared_ptr<std::atomic<int64>> generation;
  int64 serial = 0;
  Listi::ScanRows receivedRows;
  bool scanning = false, refreshPending = false;
  std::map<std::string, std::pair<int64_t, int64_t>> savedSelection;
  BMessage columnAction;
  Listi::SearchHit reveal;
  bool FilterModesAvailable() const { return path[0] == '/' && !IsSearchList(); }
  bool HasActiveLocalNameFilter() const;
  Listi::NameFilterMode FilterMode() const;
  void SetFilterMode(Listi::NameFilterMode);
  const Listi::QuickNameFilter &CurrentNameFilter() const;
  void ApplyFilter();
  void ClearRows();
};
