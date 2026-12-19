// SPDX-License-Identifier: MIT
#include "ScanRows.h"
#include "ColumnRows.h"
#include "AdaptiveColumnList.h"
#include "FlatView.h"
#include "PanelTools.h"
#include "PaneModel.h"
#include "CopyTextMenu.h"
#include "FileClipboard.h"
#include "FileSearch.h"
#include "FileDrop.h"
#include "JobSnapshot.h"
#include "MainWindow.h"
#include "MainWindowMenu.h"
#include "NameFilter.h"
#include "SearchWorker.h"
#include "DisplayPathBytes.h"
#include <FindDirectory.h>
#include <Path.h>
#include <ctime>
#include "ReadWorker.h"
#include "Shelf.h"
#include "ShelfWindow.h"
#include <Button.h>
#include <ColumnListView.h>
#include "ChronologicalColumn.h"
#include <GroupView.h>
#include <LayoutBuilder.h>
#include <MenuField.h>
#include <MenuItem.h>
#include <PopUpMenu.h>
#include "WorkspaceLayout.h"
#include <Message.h>
#include <MessageFilter.h>
#include <MessageRunner.h>
#include <StorageDefs.h>
#include <StringView.h>
#include <TextControl.h>
#include <TextView.h>
#include <Window.h>
#include <deque>
#include <exception>
#include <stdexcept>
#include <map>
#include <string>
#include <utility>
#include <vector>
#include <Catalog.h>

#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "FlatView"


namespace Listi {
namespace {
constexpr uint32 kFilterChanged = 'flfc', kCollect = 'flcl', kDeliveryCheck = 'fldc',
                 kShowOriginal = 'rcso';

// Let Haiku render and compare its native field types. Equal primary keys use
// the original path rather than the order in which the worker found the files.
template<class Field> struct FlatField : Field {
  const std::string &path;
  template<class Value> FlatField(const SearchHit &hit, Value value)
      : Field(value), path(hit.path) {}
};

template<class Column, class Field> class FlatColumn : public Column {
public:
  using Column::Column;
  int CompareFields(BField *left, BField *right) override {
    const int result = Column::CompareFields(left, right);
    if (result != 0)
      return result;
    const auto &a = static_cast<FlatField<Field> *>(left)->path;
    const auto &b = static_cast<FlatField<Field> *>(right)->path;
    return (a > b) - (a < b);
  }
};
using FlatTextColumn = FlatColumn<BStringColumn, BStringField>;

class FlatRow : public BRow {
public:
  const SearchHit &hit;
  FlatRow(const SearchHit &file, const std::string &name, bool recent)
      : BRow(24), hit(file) {
    SetField(new FlatField<BStringField>(hit, name.c_str()), 0);
    if (recent) {
      SetField(new BStringField(DisplayPathBytes(hit.relativeFolder).c_str()), 1);
      time_t modified = hit.modified;
      struct tm local;
      char stamp[32] = {};
      if (localtime_r(&modified, &local))
        strftime(stamp, sizeof(stamp), "%Y-%m-%d %H:%M:%S", &local);
      SetField(new BStringField(stamp), 2);
      return;
    }
    SetField(new FlatField<BStringField>(hit, hit.relativeFolder.c_str()), 1);
    const auto type = FileTypeKey(name);
    SetField(new FlatField<BStringField>(hit, type.empty() ? "—" : type.c_str()), 2);
    time_t modified = hit.modified;
    SetField(new FlatField<BDateField>(hit, &modified), 3);
    SetField(new FlatField<BSizeField>(hit, hit.size), 4);
  }
};

class FlatContextClick : public BMessageFilter {
  BColumnListView &list;
  const int32 pane;

public:
  FlatContextClick(BColumnListView &list, int32 pane)
      : BMessageFilter(B_MOUSE_DOWN), list(list), pane(pane) {}
  filter_result Filter(BMessage *click, BHandler **) override {
    if (!(click->GetInt32("buttons", 0) & B_SECONDARY_MOUSE_BUTTON))
      return B_DISPATCH_MESSAGE;
    BPoint point;
    if (click->FindPoint("where", &point) != B_OK)
      return B_SKIP_MESSAGE;
    if (auto *row = list.RowAt(point)) {
      list.MakeFocus();
      if (!row->IsSelected()) {
        list.DeselectAll();
        list.AddToSelection(row);
      }
      list.SetFocusRow(row);
      list.SelectionChanged();
      BMessage context(kFlatContext);
      context.AddInt32("pane", pane);
      context.AddPoint("point", list.ScrollView()->ConvertToScreen(point));
      list.Window()->MessageReceived(&context);
    }
    return B_SKIP_MESSAGE;
  }
};

class FlatResults : public AdaptiveColumnList {
  BButton *action;
  const int32 pane;
  const bool recent;

public:
  FlatResults(BButton *button, int32 panel, bool recentlyModified)
      : AdaptiveColumnList("flat results", B_WILL_DRAW | B_NAVIGABLE,
                        B_FANCY_BORDER),
        action(button), pane(panel), recent(recentlyModified) {
    if (recent) {
      SetSortingEnabled(false);
      AddColumn(new BStringColumn("Name", 195, 90, 1000, B_TRUNCATE_MIDDLE), 0);
      AddColumn(new BStringColumn("Original folder", 420, 120, 2000, B_TRUNCATE_MIDDLE), 1);
      AddColumn(new BStringColumn("Date modified", 170, 155, 340, B_TRUNCATE_END), 2);
      SetSelectionMode(B_SINGLE_SELECTION_LIST);
      SetInvocationMessage(new BMessage(kInvoke));
      return;
    }
    AddColumn(new FlatTextColumn("Name", 230, 100, 1000, B_TRUNCATE_MIDDLE), 0);
    AddColumn(
        new FlatTextColumn("Subfolder", 180, 120, 1600, B_TRUNCATE_MIDDLE),
        1);
    AddColumn(new FlatTextColumn("File type", 95, 65, 300, B_TRUNCATE_END), 2);
    AddColumn(new FlatColumn<ChronologicalColumn, BDateField>("Date modified", 160, 90, 320), 3);
    AddColumn(new FlatColumn<BSizeColumn, BSizeField>("Size", 85, 50, 220), 4);
    SetSortingEnabled(true);
    SetSelectionMode(B_MULTIPLE_SELECTION_LIST);
    SetInvocationMessage(new BMessage(kInvoke));
    ScrollView()->AddFilter(new FlatContextClick(*this, pane));
  }

  void NotifyPreview() {
    if (!recent && Window()) {
      BMessage changed(kPreviewSelection);
      changed.AddInt32("pane", pane);
      Window()->PostMessage(&changed);
    }
  }

  Job SelectedEntries() const {
    Job selection;
    // CurrentSelection follows the selection chain, not the displayed sort order.
    for (int32 i = 0; i < CountRows(); ++i) {
      const auto *row = RowAt(i);
      if (!row->IsSelected())
        continue;
      const auto &hit = static_cast<const FlatRow *>(row)->hit;
      selection.sources.push_back(hit.path);
      selection.expectedSources.emplace(hit.path, NodeIdentity{int32(hit.device), hit.node});
    }
    return selection;
  }

  void SelectVisible(uint32 command) {
    if (command == kNone)
      DeselectAll();
    else {
      for (int32 i = 0; i < CountRows(); ++i) {
        auto *row = RowAt(i);
        if (command == kInvert && row->IsSelected())
          Deselect(row);
        else
          AddToSelection(row);
      }
    }
    SelectionChanged();
  }

  bool InitiateDrag(BPoint point, bool) override {
    if (recent)
      return false;
    try {
      const auto selected = SelectedEntries();
      BMessage drag = MakeFileDrag(selected.sources, selected.expectedSources);
      DragMessage(&drag, BRect(point.x, point.y, point.x + 90, point.y + 22));
      return true;
    } catch (const std::exception &e) {
      PostMainWindowNotice(e.what());
      return false;
    }
  }

  float ContentHeight() override {
    return CountRows() > 0 ? (RowAt(0)->Height() + 1) * CountRows() : 0;
  }
  void SelectionChanged() override {
    BColumnListView::SelectionChanged();
    action->SetEnabled(CurrentSelection() != nullptr);
    NotifyPreview();
  }
};

enum class FlatKind { Directory, RecentPanel, RecentWindow };

class FlatView : public BGroupView {
  struct File {
    SearchHit hit;
    std::string name;
    FlatRow *row = nullptr;
  };

  const std::string rootPath;
  BMessenger owner;
  std::shared_ptr<Shelf> shelf;
  const bool recent;
  int32 pane;
  std::shared_ptr<std::atomic<int64>> generation =
      std::make_shared<std::atomic<int64>>(1);
  Listi::ReadWorker *worker = nullptr;
  std::shared_ptr<std::atomic<int64>> failedSerial;
  std::unique_ptr<BMessageRunner> deliveryTimer;
  // Rows refer to these immutable scan hits. Growth must not invalidate them.
  std::deque<File> files;
  BTextControl *filter = nullptr;
  BStringView *status, *shelfStatus;
  BButton *stop, *collect, *back = nullptr;
  FlatResults *results;
  std::string needle, scanState = "Scanning…";
  ScanRows receivedRows;
  bool scanning = false;

  static BStringView *Line(const char *name, const char *text) {
    auto line = new BStringView(name, text);
    line->SetExplicitMinSize(BSize(0, B_SIZE_UNSET));
    line->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));
    line->SetTruncation(B_TRUNCATE_MIDDLE);
    line->SetToolTip(text);
    return line;
  }

  void UpdateRow(File &file) {
    const bool visible = recent ||
        MatchesNameFilter(file.name.c_str(), needle.c_str()) ||
        MatchesNameFilter(file.hit.relativeFolder.c_str(), needle.c_str());
    if (visible && !file.row) {
      file.row = new FlatRow(file.hit, file.name, recent);
      results->AddRow(file.row);
    } else if (!visible && file.row) {
      results->RemoveRow(file.row);
      delete file.row;
      file.row = nullptr;
    }
  }

  void UpdateStatus() {
    results->InvalidateLayout();
    std::string text = std::to_string(results->CountRows()) + " of " +
                       std::to_string(files.size()) + " files shown. " +
                       scanState;
    status->SetText(text.c_str());
    status->SetToolTip(text.c_str());
    collect->SetEnabled(results->CurrentSelection() != nullptr);
    stop->SetEnabled(scanning);
    if (!scanning) {
      deliveryTimer.reset();
      if (recent)
        RetireReadWorker(worker);
    }
  }

  void StartScan() {
    generation->fetch_add(1);
    Listi::ClearColumnRows(*results);
    results->NotifyPreview();
    files.clear();
    receivedRows = {};
    shelfStatus->SetText("");
    shelfStatus->SetToolTip("");
    scanState = "Scanning…";

    RetireReadWorker(worker);
    failedSerial = std::make_shared<std::atomic<int64>>(-1);
    worker = NewSearchWorker(BMessenger(this), generation, failedSerial);
    StartReadWorker(worker);
    BMessage check(kDeliveryCheck);
    deliveryTimer.reset(new BMessageRunner(BMessenger(this), &check, 250000));
    BMessage request(kSearchStart);
    request.AddInt64("serial", generation->load());
    request.AddString("root", rootPath.c_str());
    request.AddBool("flat", true);
    if (recent)
      request.AddBool("recentlyModified", true);
    scanning = worker && deliveryTimer->InitCheck() == B_OK &&
               worker->PostMessage(&request) == B_OK;
    if (!scanning)
      scanState = "Incomplete: could not start scan.";
    UpdateStatus();
  }

  void Open(const std::string &path) {
    BMessage open(kOpenPaths);
    const bool sent = open.AddString("path", path.c_str()) == B_OK &&
                      open.AddString("mode", "system") == B_OK &&
                      owner.SendMessage(&open, (BHandler *)nullptr, 0) == B_OK;
    const char *notice = sent ? "Open request sent."
                              : "Open request was not sent. Try again.";
    shelfStatus->SetText(notice);
    shelfStatus->SetToolTip(notice);
  }

  void Collect() {
    if (!shelf)
      return;
    auto selected = results->SelectedEntries();
    if (selected.sources.empty())
      return;
    std::string text;
    try {
      // Do not re-capture identities after the scan or consult the active pane.
      // Shelf validates the entire selected set before adding any references.
      auto count = shelf->Add(selected.sources, selected.expectedSources);
      text = count ? std::to_string(count) + " added to Shelf."
                   : "Selection is already on the Shelf.";
      BMessage refresh(kRefreshShelf);
      owner.SendMessage(&refresh, (BHandler *)nullptr, 0);
    } catch (const std::exception &e) {
      text = e.what();
    }
    shelfStatus->SetText(text.c_str());
    shelfStatus->SetToolTip(text.c_str());
  }

  void Colors() {
    results->SetColor(B_COLOR_BACKGROUND,
                      ui_color(B_DOCUMENT_BACKGROUND_COLOR));
    results->SetColor(B_COLOR_TEXT, ui_color(B_DOCUMENT_TEXT_COLOR));
    results->SetColor(B_COLOR_SELECTION, ui_color(B_CONTROL_HIGHLIGHT_COLOR));
    results->SetColor(B_COLOR_SELECTION_TEXT, ui_color(B_CONTROL_TEXT_COLOR));
    results->SetColor(B_COLOR_NON_FOCUS_SELECTION,
                      tint_color(ui_color(B_PANEL_BACKGROUND_COLOR), .8f));
    results->Invalidate();
  }

public:
  FlatView(BMessenger target, std::shared_ptr<Shelf> collection,
           const char *path, int32 panel, FlatKind kind = FlatKind::Directory)
      : BGroupView(kind == FlatKind::RecentPanel ? "recently modified view" : "flat view", B_VERTICAL, 5),
        rootPath(path), owner(target), shelf(std::move(collection)), recent(kind != FlatKind::Directory), pane(panel) {
    auto root = Line("flat root", (std::string("Folder: ") + path).c_str());
    BView *display;
    if (recent) {
      root->SetText(("Recently modified: last seven days in " + rootPath).c_str());
      root->SetToolTip(root->Text());
      auto *refresh = new BButton("refresh recently modified", B_TRANSLATE("Refresh"), new BMessage(kRefresh));
      display = refresh;
    } else {
      auto *modes = new BPopUpMenu("View");
      for (int32 i = 0; i <= FlatMode; ++i) {
        auto *choice = new BMessage(kGridMode);
        choice->AddInt32("mode", i);
        auto *item = new BMenuItem(ViewModeLabel(i), choice);
        modes->AddItem(item);
        item->SetTarget(owner);
        item->SetMarked(i == FlatMode);
      }
      display = new BMenuField("flat display mode", B_TRANSLATE("View:"), modes);
    }
    if (!recent) {
      filter = new BTextControl("flat filter", B_TRANSLATE("Filter:"), "", nullptr);
      filter->SetToolTip(B_TRANSLATE("Filter by file name or subfolder"));
      filter->SetModificationMessage(new BMessage(kFilterChanged));
      filter->TextView()->SetMaxBytes(B_PATH_NAME_LENGTH);
    }
    status = Line("flat status", "");
    shelfStatus = Line("flat Shelf status", "");
    stop =
        new BButton("cancel flat scan", B_TRANSLATE("Stop scan"), new BMessage(kSearchStop));
    collect = recent ? new BButton("show original", B_TRANSLATE("Show Original"), new BMessage(kShowOriginal))
                     : new BButton("add flat selection", B_TRANSLATE("Add to Shelf"), new BMessage(kCollect));
    results = new FlatResults(collect, pane, recent);
    BLayoutBuilder::Group<> layout(this);
    layout.SetInsets(5);
    auto header = layout.AddGroup(B_HORIZONTAL, 8);
    header.Add(root).Add(display);
    if (kind != FlatKind::RecentWindow) {
      auto *close = new BMessage(kClosePanelPage);
      close->AddInt32("pane", pane);
      close->AddInt32("closingPage", int32(recent ? PanelPage::RecentlyModified : PanelPage::Flat));
      back = new BButton("back to folder", "×", close);
      back->SetToolTip(B_TRANSLATE("Back to folder"));
      header.Add(back);
    }
    header.End();
    if (filter)
      layout.AddGroup(B_HORIZONTAL, 8).Add(filter).Add(stop).End();
    layout.Add(results).Add(status);
    auto actions = layout.AddGroup(B_HORIZONTAL, 8);
    actions.Add(shelfStatus);
    if (recent)
      actions.Add(stop);
    actions.Add(collect);
    Colors();
  }

  std::string SelectedFile() const {
    auto *row = static_cast<FlatRow *>(results->CurrentSelection());
    if (!row || results->CurrentSelection(row) || !SameSearchEntry(row->hit))
      return {};
    return row->hit.path;
  }

  Job SelectedEntries() const { return results->SelectedEntries(); }

  void AllAttached() override {
    BGroupView::AllAttached();
    if (filter)
      filter->SetTarget(this);
    stop->SetTarget(this);
    results->SetTarget(this);
    collect->SetTarget(this);
    if (recent)
      static_cast<BButton *>(FindView("refresh recently modified"))->SetTarget(this);
    if (back) BindPanelClose(*back, *this);
    if (!worker && (!recent || back))
      StartScan();
  }

  ~FlatView() {
    generation->fetch_add(1);
    RetireReadWorker(worker);
    results->Clear();
  }

  void MessageReceived(BMessage *message) override {
    switch (message->what) {
    case kFlatView:
      if (filter)
        filter->MakeFocus();
      else
        results->MakeFocus();
      break;
    case kRecentlyModified:
      pane = message->GetInt32("pane", pane);
      [[fallthrough]];
    case kRefresh:
      StartScan();
      break;
    case kFilterChanged:
      if (!filter)
        break;
      needle = filter->Text();
      for (auto &file : files)
        UpdateRow(file);
      results->NotifyPreview();
      UpdateStatus();
      break;
    case kAll:
    case kNone:
    case kInvert:
      results->SelectVisible(message->what);
      break;
    case kFlatContext: {
      auto *first = results->CurrentSelection();
      if (recent || !first)
        break;
      const auto selection = results->SelectedEntries();
      BPopUpMenu menu("Flat View file actions", false, false);
      auto *open = new BMenuItem(B_TRANSLATE("Open"), new BMessage(kOpenSystem));
      open->SetEnabled(results->CurrentSelection(first) == nullptr);
      menu.AddItem(open);
      menu.AddItem(new BMenuItem(B_TRANSLATE("Copy"), new BMessage(kClipboardCopy)));
      menu.AddItem(new BMenuItem(B_TRANSLATE("Cut"), new BMessage(kClipboardCut)));
      AddCopyTextMenu(menu, true, true, true);
      menu.AddSeparatorItem();
      menu.AddItem(new BMenuItem(B_TRANSLATE("Add to Shelf"), new BMessage(kAddToShelf)));
      if (auto *choice = menu.Go(message->GetPoint("point", BPoint()), false, true, false)) {
        const uint32 action = choice->Message()->what;
        if (action == kCopyNames || action == kCopyPaths || action == kCopyRelative) {
          try {
            CopySelectionText(action, selection.sources, rootPath);
            shelfStatus->SetText(B_TRANSLATE("Selection copied as text."));
          } catch (const std::exception &error) {
            shelfStatus->SetText(error.what());
          }
        } else
          Window()->MessageReceived(choice->Message());
      }
      break;
    }
    case kInvoke: {
      auto *row = static_cast<FlatRow *>(results->FocusRow());
      if (!row || (recent && !row->IsSelected()))
        break;
      if (!SameSearchEntry(row->hit)) {
        shelfStatus->SetText(B_TRANSLATE("The selected file changed. Refresh the view."));
        break;
      }
      Open(row->hit.path);
      break;
    }
    case kShowOriginal: {
      auto *row = static_cast<FlatRow *>(results->CurrentSelection());
      if (!row)
        break;
      const auto &hit = row->hit;
      BMessage reveal(kRevealSearch);
      if (!SameSearchEntry(hit)) {
        shelfStatus->SetText(B_TRANSLATE("The selected file changed. Refresh the view."));
      } else if (reveal.AddInt32("pane", pane) != B_OK ||
                 reveal.AddString("path", hit.path.c_str()) != B_OK ||
                 reveal.AddInt64("device", hit.device) != B_OK ||
                 reveal.AddInt64("node", hit.node) != B_OK ||
                 owner.SendMessage(&reveal, (BHandler *)nullptr, 0) != B_OK) {
        shelfStatus->SetText(B_TRANSLATE("Could not show the original file."));
      }
      break;
    }
    case kOpenSystem:
    case kClipboardCopy:
    case kClipboardCut:
    case kCopyPaths: {
      try {
        auto selected = results->SelectedEntries();
        if (message->what == kOpenSystem) {
          if (selected.sources.size() != 1)
            throw std::runtime_error("Select exactly one file.");
          FreezeLocalJob(selected);
          Open(selected.sources.front());
        } else {
          const bool text = message->what == kCopyPaths;
          if (text)
            CopySelectionText(message->what, selected.sources, rootPath);
          else
            PutFileClipboard(selected.sources, message->what == kClipboardCut,
                             be_clipboard, selected.expectedSources);
          const char *notice = text ? "Selection copied as text."
                               : message->what == kClipboardCut ? "Files marked for moving."
                                                               : "Files copied to clipboard.";
          shelfStatus->SetText(notice);
          shelfStatus->SetToolTip(notice);
        }
      } catch (const std::exception &e) {
        shelfStatus->SetText(e.what());
        shelfStatus->SetToolTip(e.what());
      }
      break;
    }
    case kAddToShelf:
    case kCollect:
      Collect();
      break;
    case kDeliveryCheck:
      if (scanning && failedSerial->load() == generation->load()) {
        generation->fetch_add(1);
        scanning = false;
        scanState = "Incomplete: results could not be delivered.";
        UpdateStatus();
      }
      break;
    case kSearchStop:
      if (scanning) {
        generation->fetch_add(1);
        scanning = false;
        scanState = "Incomplete: scan stopped.";
        UpdateStatus();
      }
      break;
    case kSearchBegin:
      break; // No revisions or live updates in Flat View.
    case kSearchRows: {
      if (!scanning || message->GetInt64("serial", -1) != generation->load())
        break;
      receivedRows.Read(*message, "hit", [&](const BMessage &item) {
        SearchHit hit{item.GetString("path", ""), item.GetInt64("device", -1),
                      item.GetInt64("node", -1), item.GetString("folder", ""),
                      item.GetInt64("size", 0), item.GetInt64("date", 0)};
        std::string name = hit.path.substr(hit.path.find_last_of('/') + 1);
        if (recent)
          name = DisplayPathBytes(name);
        auto &file = files.emplace_back(File{std::move(hit), std::move(name)});
        UpdateRow(file);
      });
      UpdateStatus();
      break;
    }
    case kSearchDone: {
      if (!scanning || message->GetInt64("serial", -1) != generation->load())
        break;
      scanning = false;
      const std::string error = message->GetString("error", "");
      const int64 skipped = message->GetInt64("skipped", 0);
      if (!error.empty())
        scanState = "Incomplete: " + error;
      else if (message->GetBool("cancelled", false))
        scanState = "Incomplete: scan interrupted.";
      else if (!receivedRows.Complete(*message))
        scanState = "Incomplete: could not read all results. Refresh to retry.";
      else if (message->GetBool("limited", false))
        scanState = "Incomplete: scan limit reached.";
      else if (skipped)
        scanState = "Incomplete: " + std::to_string(skipped) +
                    " entries or folders skipped.";
      else if (message->GetBool("capped", false))
        scanState = "Showing the newest " + std::to_string(files.size()) +
                    " files; older matches were omitted.";
      else
        scanState = "Scan complete.";
      UpdateStatus();
      break;
    }
    case B_COLORS_UPDATED:
      BGroupView::MessageReceived(message);
      Colors();
      break;
    default:
      BGroupView::MessageReceived(message);
      break;
    }
  }
};

class RecentlyModifiedWindow : public BWindow {
public:
  RecentlyModifiedWindow(BMessenger owner, const char *home, int32 pane)
      : BWindow(BRect(100, 90, 935, 620), B_TRANSLATE("Recently modified"),
                B_TITLED_WINDOW, B_AUTO_UPDATE_SIZE_LIMITS),
        view(new FlatView(owner, nullptr, home, pane, FlatKind::RecentWindow)) {
    BLayoutBuilder::Group<>(this, B_VERTICAL).Add(view);
    AddShortcut('L', B_COMMAND_KEY, new BMessage(kRefresh), view);
    AddShortcut('W', B_COMMAND_KEY, new BMessage(B_QUIT_REQUESTED));
    PostMessage(kRefresh, view);
  }
  void MessageReceived(BMessage *message) override {
    if (message->what == kRecentlyModified) {
      view->MessageReceived(message);
      Activate();
      return;
    }
    BWindow::MessageReceived(message);
  }

private:
  FlatView *view;
};

bool RecentRoot(BPath &home) {
  if (find_directory(B_USER_DIRECTORY, &home) == B_OK) return true;
  PostMainWindowNotice("Could not find the home folder.");
  return false;
}
}

BView *CreateRecentlyModifiedView(BMessenger owner, int32 pane) {
  BPath home;
  if (!RecentRoot(home)) return nullptr;
  return new FlatView(owner, nullptr, home.Path(), pane, FlatKind::RecentPanel);
}

void OpenRecentlyModified(BMessenger owner, BMessenger &window, int32 pane) {
  BMessage reopen(kRecentlyModified);
  reopen.AddInt32("pane", pane);
  if (window.IsValid() && window.SendMessage(&reopen) == B_OK)
    return;
  BPath home;
  if (!RecentRoot(home)) return;
  auto *opened = new RecentlyModifiedWindow(owner, home.Path(), pane);
  window = BMessenger(opened);
  opened->Show();
}

Job FlatSelection(const BView &view) {
  return static_cast<const FlatView &>(view).SelectedEntries();
}

BView *CreateFlatView(BMessenger owner, std::shared_ptr<Shelf> shelf,
                      const char *root, int32 pane) {
  return new FlatView(owner, std::move(shelf), root, pane);
}

std::string FlatSelectedFile(const BView &view) {
  return static_cast<const FlatView &>(view).SelectedFile();
}
}
