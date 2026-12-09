// SPDX-License-Identifier: MIT
#include "AdaptiveScrollView.h"
#include "JobResultsView.h"
#include "OperationQueue.h"
#include "ThemeTextView.h"
#include "VirtualFile.h"
#include "DisplayPathBytes.h"
#include "ChecksumManifestWindow.h"
#include "ViewVisibility.h"
#include <MenuField.h>
#include <MenuItem.h>
#include <PopUpMenu.h>
#include <cstdio>
#include <Button.h>
#include <LayoutBuilder.h>
#include <TextControl.h>
#include <ListView.h>
#include <StringItem.h>
#include <StringView.h>
#include <algorithm>
#include <ctime>
#include <Catalog.h>

#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "JobResultsView"


namespace {
constexpr uint32 kSelectReport = 'jslr', kPreviousPage = 'jprp',
                 kNextPage = 'jnxp', kCancelWaiting = 'jcnw',
                 kMoveWaitingFront = 'jpri', kMoveWaitingBack = 'jbak',
                 kClearFinished = 'jclr', kCloseDetail = 'jcld', kSaveReceipt = 'jrcp';
constexpr uint32 kLoadSaved = 'jlds', kPreviewRetry = 'jprr', kConfirmRetry = 'jcrr',
                 kCancelRetry = 'jcnr', kChooseRetry = 'jchr', kReviewRemainder = 'jrrm', kConfirmRemainder = 'jcrm';

constexpr uint32 kFindRecent = 'jfrc';
constexpr uint32 kRemainderSelection = 'jrsl';

constexpr size_t kPageSize = Listi::JobReportStore::kPageSize;
constexpr int32 kRecentLimit = 64;
class ResultItem : public BStringItem {
public:
  explicit ResultItem(int64 id) : BStringItem(""), id(id) {}
  const int64 id;
};

class ResultList : public BListView {
public:
  explicit ResultList(const char *name) : BListView(name) {}
  void SetOrder(const std::vector<BListItem *> &order) {
    const int32 selectedIndex = CurrentSelection();
    auto *selection = ItemAt(selectedIndex);
    for (size_t i = 0; i < order.size(); ++i) {
      if (ItemAt(i) == order[i]) continue;
      const int32 from = IndexOf(order[i]);
      // Moving a different item across the selection can change its index.
      // Restore by item identity without sending intermediate selection events.
      if (!reordering) {
        reordering = true;
        DeselectAll();
      }
      MoveItem(from, i);
    }
    if (reordering) {
      if (selection) {
        const auto index = IndexOf(selection);
        Select(index);
        if (index != selectedIndex) ScrollToSelection();
      }
      reordering = false;
    }
  }
  void SelectionChanged() override {
    if (reordering) return;
    auto *item = static_cast<ResultItem *>(ItemAt(CurrentSelection()));
    if (item) {
      BMessage select(kSelectReport);
      select.AddInt64("operation", item->id);
      Messenger().SendMessage(&select, static_cast<BHandler *>(nullptr), 0);
    }
    BListView::SelectionChanged();
  }

private:
  bool reordering = false;
};
}

// A column is one measured interval, oldest on the left. Keep the scale in
// the adjacent reading, including when the view is shorter than the label.
class CopyRateGraph : public BView {
public:
  CopyRateGraph() : BView("copy rate graph", B_WILL_DRAW | B_FULL_UPDATE_ON_RESIZE) {
    SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
    SetExplicitMinSize(BSize(90, 22));
    SetExplicitPreferredSize(BSize(130, 22));
    SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, 22));
    SetToolTip(B_TRANSLATE("Recent measured intervals, oldest to newest. Column height is relative to peak."));
  }
  void SetHistory(const Listi::CopyRateHistory &samples) {
    history = samples;
    Invalidate();
  }
  void Draw(BRect) override {
    const BRect area = Bounds().InsetByCopy(1, 1);
    SetHighUIColor(B_CONTROL_BORDER_COLOR);
    StrokeLine(area.LeftBottom(), area.RightBottom());
    if (!history.count) return;
    const auto peak = *std::max_element(history.values.begin(), history.values.begin() + history.count);
    const float width = (area.Width() + 1) / Listi::CopyRateHistory::Capacity;
    SetHighUIColor(B_STATUS_BAR_COLOR);
    for (size_t i = 0; i < history.count; ++i) {
      const float left = area.left + i * width;
      const float height = peak > 0 ? area.Height() * history.values[i] / peak : 0;
      FillRect(BRect(left, area.bottom - height, left + width - 1, area.bottom));
    }
  }
private:
  Listi::CopyRateHistory history;
};

std::string Listi::TimestampedActivity(const std::string &line) {
  const time_t now = std::time(nullptr);
  struct tm local;
  char timestamp[24] = "Time unavailable";
  if (localtime_r(&now, &local))
    std::strftime(timestamp, sizeof(timestamp), "%Y-%m-%d %H:%M:%S", &local);
  return std::string(timestamp) + "  " + line;
}

JobResultsView::JobResultsView(OperationQueue *owner, BMessenger target)
    : BGroupView(B_VERTICAL, 3), browser(target), queue(owner) {
  auto section = [](const char *name, const char *label, BListView *&list,
                    float height) {
    auto *group = new BGroupView(B_VERTICAL, 2);
    list = new ResultList(name);
    auto *scroll = new Listi::AdaptiveScrollView(nullptr, list, true);
    scroll->SetExplicitMinSize(BSize(180, height));
    scroll->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, height));
    auto *heading = new BStringView(nullptr, label);
    heading->SetFont(be_bold_font);
    BLayoutBuilder::Group<>(group).Add(heading).Add(scroll);
    group->Hide();
    return group;
  };
  activeGroup = section("active jobs", B_TRANSLATE("Active and queued"), active, 42);
  recentGroup = section("recent events", B_TRANSLATE("Recent activity"), recent, 105);
  jobs = new BPopUpMenu("Recent activity");
  auto overview = new BMenuItem(B_TRANSLATE("Recent activity"), new BMessage(kSelectReport));
  jobs->AddItem(overview);
  overview->SetMarked(true);
  auto field = new BMenuField("job-picker", B_TRANSLATE("Job:"), jobs);
  field->SetExplicitMinSize(BSize(140, B_SIZE_UNSET));
  field->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));
  previous =
      new BButton("previous-results", B_TRANSLATE("Previous"), new BMessage(kPreviousPage));
  next = new BButton("next-results", B_TRANSLATE("Next"), new BMessage(kNextPage));
  auto *orderMenu = new BPopUpMenu("Queue order", false, false);
  queueOrder = new BMenuField("queue-order", nullptr, orderMenu);
  moveFront = new BMenuItem(B_TRANSLATE("Move to front"), nullptr);
  moveBack = new BMenuItem(B_TRANSLATE("Move to back"), nullptr);
  orderMenu->AddItem(moveFront);
  orderMenu->AddItem(moveBack);
  queueOrder->SetToolTip(B_TRANSLATE("Reorder this copy among waiting jobs in this window. The running job "
                         "continues, and jobs with a busy destination may still have to wait."));
  cancelWaiting = new BButton("cancel-waiting", B_TRANSLATE("Cancel queued job"),
                              new BMessage(kCancelWaiting));
  clear = new BButton("clear-finished", B_TRANSLATE("Clear finished"),
                      new BMessage(kClearFinished));
  clear->SetToolTip(
      B_TRANSLATE("Clear finished receipts, except those with an unread notice. Files are unchanged."));
  receipt = new BButton("save-copy-receipt", B_TRANSLATE("Save copy receipt…"), new BMessage(kSaveReceipt));
  loadSaved = new BButton("load-saved-copies", B_TRANSLATE("Saved copies"), new BMessage(kLoadSaved));
  previewRetry = new BButton("preview-retry", B_TRANSLATE("Preview retry…"), new BMessage(kPreviewRetry));
  reviewRemainder = new BButton("review-remainder", B_TRANSLATE("Review remaining files…"), new BMessage(kReviewRemainder));
  confirmRetry = new BButton("confirm-retry", B_TRANSLATE("Confirm retry"), new BMessage(kConfirmRetry));
  cancelRetry = new BButton("cancel-retry", B_TRANSLATE("Cancel"), new BMessage(kCancelRetry));
  retryNames = new BPopUpMenu("Failed files");
  retryField = new BMenuField("retry-picker", B_TRANSLATE("Retry file:"), retryNames);
  close =
      new BButton("close result", B_TRANSLATE("Close details"), new BMessage(kCloseDetail));
  text = new ThemeTextView("history", B_DOCUMENT_BACKGROUND_COLOR,
                           B_DOCUMENT_TEXT_COLOR);
  text->MakeEditable(false);
  text->MakeSelectable(true);
  text->SetWordWrap(true);
  remainderFiles = new BListView("resume-files", B_MULTIPLE_SELECTION_LIST);
  remainderFiles->SetSelectionMessage(new BMessage(kRemainderSelection));
  remainderScroll = new Listi::AdaptiveScrollView("resume-files-scroll", remainderFiles, true);
  remainderScroll->SetExplicitMinSize(BSize(150, 85));
  remainderScroll->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, 105));
  auto scroll = new Listi::AdaptiveScrollView("history-scroll", text, false);
  scroll->SetExplicitMinSize(BSize(260, 85));
  scroll->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, 135));
  ratePanel = new BGroupView(B_VERTICAL, 1);
  destinationLabel = new BStringView("copy rate destination", "");
  destinationLabel->SetExplicitMinSize(BSize(0, B_SIZE_UNSET));
  destinationLabel->SetExplicitPreferredSize(BSize(180, B_SIZE_UNSET));
  destinationLabel->SetTruncation(B_TRUNCATE_MIDDLE);
  destinationLink = new BButton("open receipt copy destination", "", nullptr);
  destinationLink->SetFlat(true);
  destinationLink->SetExplicitMinSize(BSize(0, B_SIZE_UNSET));
  destinationLink->SetExplicitPreferredSize(BSize(180, B_SIZE_UNSET));
  destinationLink->Hide();
  rateLabel = new BStringView("copy rate reading", "");
  rateGraph = new CopyRateGraph();
  BLayoutBuilder::Group<>(ratePanel)
      .Add(destinationLabel).Add(destinationLink)
      .AddGroup(B_HORIZONTAL, 6).Add(rateLabel).Add(rateGraph).End();
  detailGroup = new BGroupView(B_VERTICAL, 2);
  BLayoutBuilder::Group<>(detailGroup)
      .Add(ratePanel)
      .AddGroup(B_HORIZONTAL, 4).Add(scroll).Add(remainderScroll).End()
      .AddGroup(B_HORIZONTAL, 4).Add(receipt).Add(previewRetry).Add(reviewRemainder).Add(retryField)
      .Add(confirmRetry).Add(cancelRetry).AddGlue().End()
      .AddGroup(B_HORIZONTAL, 4)
      .Add(previous)
      .Add(next)
      .Add(queueOrder)
      .Add(cancelWaiting)
      .AddGlue()
      .Add(close)
      .End();
  activityQuery = new BTextControl("activity-query", B_TRANSLATE("Find in recent summaries:"), "",
                                   new BMessage(kFindRecent));
  searchStatus = new BStringView("activity-search-status", "");
  BLayoutBuilder::Group<>(recentGroup)
      .AddGroup(B_HORIZONTAL, 4)
      .AddGlue()
      .Add(activityQuery)
      .Add(searchStatus)
      .Add(clear)
      .End();
  BLayoutBuilder::Group<>(this, B_VERTICAL, 3)
      .AddGroup(B_HORIZONTAL, 4).Add(field).Add(loadSaved).End()
      .Add(activeGroup)
      .Add(recentGroup)
      .Add(detailGroup);
  Display();
}
JobResultsView::~JobResultsView() {
  active->MakeEmpty();
  recent->MakeEmpty();
  ClearRemainderFiles();
  for (auto &row : rows)
    delete row.second.item;
}
void JobResultsView::SetDetached(bool detached) {
  // A popup can devote its remaining height to receipts. An embedded report
  // shares that space with the file panels and should remain compact.
  recent->Parent()->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, detached ? B_SIZE_UNLIMITED : 105));
}
void JobResultsView::AttachedToWindow() {
  BGroupView::AttachedToWindow();
  jobs->SetTargetForItems(this);
  destinationLink->SetTarget(browser);
  active->SetTarget(this);
  recent->SetTarget(this);
  activityQuery->SetTarget(this);
  activityQuery->SetToolTip(B_TRANSLATE("Enter literal text and press Enter to find the next matching summary."));
  remainderFiles->SetTarget(this);
  queueOrder->Menu()->SetTargetForItems(this);
  for (auto button : {previous, next, cancelWaiting, clear, close, receipt, loadSaved, previewRetry, reviewRemainder, cancelRetry, confirmRetry})
    button->SetTarget(this);
}
void JobResultsView::Label(Row &row, const std::string &label) {
  row.item->SetText(label.substr(0, label.find('\n')).c_str());
  if (!row.recent && row.pickerItem) row.pickerItem->SetLabel(row.item->Text());
  auto *list = row.recent ? recent : active;
  BFont font;
  list->GetFont(&font);
  row.item->Update(list, &font);
  list->InvalidateItem(list->IndexOf(row.item));
}
void JobResultsView::IndexJob(int64 id, Row& row) {
  auto* message = new BMessage(kSelectReport);
  message->AddInt64("operation", id);
  row.pickerItem = new BMenuItem(row.title.c_str(), message);
  jobs->AddItem(row.pickerItem, 1);
  row.pickerItem->SetTarget(this);
}
void JobResultsView::Accepted(int64 id, const char *title, bool deferred,
                              const char *destination, bool canReorder) {
  if (rows.count(id))
    return;
  auto *item = new ResultItem(id);
  auto &row = rows.emplace(id, Row{item, "#" + std::to_string(id) + " " + title,
                                   "", "", false, true})
                  .first->second;
  row.rateDestination = destination;
  row.canReorder = canReorder;
  IndexJob(id, row);
  active->AddItem(item);
  Label(row, (deferred ? "Recording sources: " : "Queued: ") + row.title);
  if (deferred) ShowReceipt(id);
  Listi::SetViewVisible(activeGroup, true);
}
void JobResultsView::SetQueueOrder(const std::vector<int64> &ids) {
  std::vector<BListItem *> order;
  order.reserve(ids.size());
  for (const auto id : ids) {
    const auto row = rows.find(id);
    if (row != rows.end() && !row->second.recent)
      order.push_back(row->second.item);
  }
  static_cast<ResultList *>(active)->SetOrder(order);
}
bool JobResultsView::Unfinished(int64 id) const {
  auto it = rows.find(id);
  return it != rows.end() && !it->second.recent;
}
void JobResultsView::AwaitReconnect(int64 id) {
  auto it = rows.find(id);
  if (it != rows.end()) Label(it->second, "Waiting for reconnect: " + it->second.title);
}
void JobResultsView::ReconnectQueued(int64 id, const BMessage &event) {
  auto row = rows.find(id);
  if (row == rows.end() || !row->second.waiting) return;
  Label(row->second, "Backup disk verified; queued: " + row->second.title);
  UpdateRate(id, event);
  if (selected == id) Display();
}
void JobResultsView::Started(int64 id) {
  auto found = rows.find(id);
  if (found == rows.end())
    return;
  auto &row = found->second;
  row.waiting = false;
  Label(row, "Running: " + row.title);
  if (selected == id)
    Display();
}
void JobResultsView::Finished(const BMessage &event) {
  UpdateRate(event.GetInt64("operation", 0),event);
  auto found = rows.find(event.GetInt64("operation", 0));
  if (found == rows.end() || found->second.recent)
    return;
  auto &row = found->second;
  if (row.pickerItem) {
    const char* state = event.GetBool("cancelled",false) ? "Cancelled" :
                        event.GetBool("complete",false) ? "Done" : "Review";
    row.pickerItem->SetLabel((row.title + " (" + state + ")").c_str());
  }
  BMessage destination;
  if (event.FindMessage("openDestination", &destination) == B_OK)
    row.openDestination = destination;
  active->RemoveItem(row.item);
  row.recent = true;
  row.waiting = false;
  recent->AddItem(row.item, 0);
  if (selected == found->first)
    recent->Select(0);
  Listi::SetViewVisible(activeGroup, active->CountItems() > 0);
}
int64 JobResultsView::AddActivity(const std::string &entry, int64 operation,
                                  const std::string &details,
                                  const std::string &caption) {
  const int64 id = operation ? operation : nextNotice--;
  auto found = rows.find(id);
  if (found == rows.end()) {
    auto *item = new ResultItem(id);
    found = rows.emplace(id, Row{item, "", "", "", true, false}).first;
    recent->AddItem(item, 0);
  }
  auto &row = found->second;
  // Keep earlier decisions and file errors with their job, not as extra jobs.
  // All file outcomes and errors are also paged from the queue's job report.
  if (!row.receipt.empty() && row.notes.size() + row.receipt.size() < 65536)
    row.notes += row.receipt + "\n";
  row.receipt = entry + details;
  Label(row, caption);
  if (row.recent) {
    const int32 index = recent->IndexOf(row.item);
    if (index > 0) recent->MoveItem(index, 0);
    Listi::SetViewVisible(recentGroup, true);
    for (int32 index = recent->CountItems() - 1;
         recent->CountItems() > kRecentLimit && index > 0; --index) {
      const auto old = static_cast<ResultItem *>(recent->ItemAt(index))->id;
      if (!queue->HasUnreadReceipt(old) && old != selected)
        Remove(old);
    }
    if (selected == 0)
      recent->ScrollTo(B_ORIGIN);
  }
  if (selected == id)
    Display();
  return id;
}
void JobResultsView::Remove(int64 id) {
  auto found = rows.find(id);
  if (found == rows.end())
    return;
  saved.erase(id);
  if (found->second.pickerItem) {
    jobs->RemoveItem(found->second.pickerItem);
    delete found->second.pickerItem;
  }
  recent->RemoveItem(found->second.item);
  delete found->second.item;
  rows.erase(found);
  if (selected == id)
    Select(0);
}
void JobResultsView::FindRecent() {
  const std::string query = activityQuery->Text();
  searchStatus->SetText("");
  if (query.empty()) return;
  const int32 count = recent->CountItems();
  int32 index = recent->CurrentSelection();
  for (int32 visited = 0; visited < count; ++visited) {
    index = (index + 1) % count;
    const auto *item = static_cast<ResultItem *>(recent->ItemAt(index));
    const auto &row = rows.at(item->id);
    if (std::string(item->Text()).find(query) != std::string::npos ||
        row.receipt.find(query) != std::string::npos ||
        row.notes.find(query) != std::string::npos) {
      ShowReceipt(item->id);
      return;
    }
  }
  searchStatus->SetText(B_TRANSLATE("No match"));
}

void JobResultsView::ShowRecent() {
  Select(0);
  recent->ScrollTo(B_ORIGIN);
}
void JobResultsView::ShowReceipt(int64 id) {
  const auto found = rows.find(id);
  if (found == rows.end()) {
    ShowRecent();
    return;
  }
  auto *list = found->second.recent ? recent : active;
  list->Select(list->IndexOf(found->second.item));
  list->ScrollToSelection();
  Select(id);
}
void JobResultsView::Select(int64 id) {
  if (id && !rows.count(id))
    return;
  if (id && rows.at(id).pickerItem) rows.at(id).pickerItem->SetMarked(true);
  else jobs->ItemAt(0)->SetMarked(true);
  selected = id;
  first = 0;
  if (!id || rows.at(id).recent)
    active->DeselectAll();
  if (!id || !rows.at(id).recent)
    recent->DeselectAll();
  Display();
}
std::shared_ptr<const OperationQueue::JobReport> JobResultsView::Report(int64 id) {
  auto found = saved.find(id);
  return found == saved.end() ? queue->Report(id) : found->second;
}
void JobResultsView::UpdateRate(int64 id, const BMessage &event) {
  const auto row = rows.find(id);
  if (row == rows.end() || row->second.recent) return;
  const char *destination = event.GetString("rateDestination", nullptr);
  if (destination) row->second.rateDestination = destination;
  double sample;
  if (event.FindDouble("copyRate", 0, &sample) == B_OK) {
    auto &rates = row->second.rates;
    rates.count = 0;
    for (int32 i = 0; i < int32(Listi::CopyRateHistory::Capacity) &&
         event.FindDouble("copyRate", i, &sample) == B_OK; ++i)
      rates.Append(sample);
  } else if (!destination) return;
  if (selected == id) DisplayRate();
}

void JobResultsView::DisplayRate() {
  const auto row = rows.find(selected);
  const bool visible = row != rows.end() && !row->second.rateDestination.empty();
  Listi::SetViewVisible(ratePanel, visible);
  if (!visible) return;
  const auto destination = "Copy speed to: " + Listi::DisplayPathBytes(row->second.rateDestination);
  const auto &link = row->second.openDestination;
  Listi::SetViewVisible(destinationLink, link.has_value());
  Listi::SetViewVisible(destinationLabel, !link.has_value());
  if (link) {
    destinationLink->SetLabel(destination.c_str());
    destinationLink->SetMessage(new BMessage(*link));
    destinationLink->SetToolTip((destination + "\nOpen this destination folder in a new tab").c_str());
  } else {
    destinationLabel->SetText(destination.c_str());
    destinationLabel->SetToolTip(destination.c_str());
  }
  const auto &rates = row->second.rates;
  Listi::SetViewVisible(rateGraph, rates.count != 0);
  if (!rates.count) {
    rateLabel->SetText(B_TRANSLATE("No transfer measured"));
    return;
  }
  constexpr double mib = 1024.0 * 1024.0;
  const auto peak = *std::max_element(rates.values.begin(), rates.values.begin() + rates.count);
  char label[128];
  std::snprintf(label, sizeof(label), "Last %.3g MiB/s · peak %.3g MiB/s",
                rates.values[rates.count - 1] / mib, peak / mib);
  rateLabel->SetText(label);
  rateGraph->SetHistory(rates);
}

void JobResultsView::ClearRemainderFiles() {
  for (int32 i = remainderFiles->CountItems() - 1; i >= 0; --i)
    delete remainderFiles->RemoveItem(i);
}

void JobResultsView::Display() {
  DisplayRate();
  ++previewSerial;
  candidates.clear();
  Listi::SetViewVisible(remainderScroll, false);
  ClearRemainderFiles();
  confirmRetry->SetEnabled(true);
  confirmRetry->SetLabel(B_TRANSLATE("Confirm retry"));
  Listi::SetViewVisible(reviewRemainder, false);
  Listi::SetViewVisible(retryField, false);
  Listi::SetViewVisible(cancelRetry, false);
  Listi::SetViewVisible(confirmRetry, false);
  for (auto *button : {previewRetry, receipt}) Listi::SetViewVisible(button, true);
  previewRetry->SetEnabled(false);
  receipt->SetEnabled(false);

  Listi::SetViewVisible(detailGroup, selected != 0);
  if (!selected)
    return;
  const auto &row = rows.at(selected);
  std::string page = row.receipt.empty() ? row.item->Text() : row.receipt;
  bool hasPrevious = false, hasNext = false;
  if (auto report = Report(selected)) {
    auto save = new BMessage(kSaveReceipt);
    save->AddInt64("operation", selected);
    receipt->SetMessage(save);
    receipt->SetEnabled(report->details->CanSaveReceipt());
    previewRetry->SetEnabled(report->details->CanPreviewRetry());
    Listi::SetViewVisible(reviewRemainder, report->details->HasCopyRemainder());
    const auto &outcomes = report->details->CopyOutcomeSummary();
    if (!outcomes.empty()) page += "\n" + outcomes;
    if (page.find(report->summary) == std::string::npos)
      page += "\n" + report->summary + "\n";

    const auto details = report->details->Page(first, kPageSize);
    const size_t end = std::min(details.total, first + kPageSize);
    if (details.incomplete)
      page += "\nSome report details could not be stored or read.";
    if (details.total > kPageSize)
      page += "\nShowing " + std::to_string(first + 1) + " to " +
              std::to_string(end) + " of " + std::to_string(details.total) +
              "\n";
    for (const auto &error : details.errors)
      page += "\nError: " + error + "\n";
    for (const auto &e : details.outcomes) {
      page += "\n" + Listi::OutcomeLabel(e.status) + ": " + Listi::DisplayPathBytes(e.source);
      if (!e.destination.empty())
        page += "\n  Destination: " + Listi::DisplayPathBytes(e.destination);
      if (!e.detail.empty())
        page += "\n  " + e.detail;
      else if (!outcomes.empty() && e.status == "unprocessed")
        page += "\n  No delivery was recorded.";
      else if (!outcomes.empty() && e.status == "skipped")
        page += "\n  Skipped during copy; no delivery recorded for this entry.";
      page += "\n";
    }
    hasPrevious = first > 0;
    hasNext = end < details.total;
  }
  if (!row.notes.empty())
    page += "\nEarlier in this job:\n" + row.notes;
  for (auto *button : {previous, next})
    Listi::SetViewVisible(button, hasPrevious || hasNext);
  previous->SetEnabled(hasPrevious);
  next->SetEnabled(hasNext);
  const bool reorderable = row.waiting && row.canReorder;
  Listi::SetViewVisible(queueOrder, reorderable);
  queueOrder->SetEnabled(reorderable);
  if (reorderable) {
    auto *front = new BMessage(kMoveWaitingFront);
    front->AddInt64("operation", selected);
    moveFront->SetMessage(front);
    auto *back = new BMessage(kMoveWaitingBack);
    back->AddInt64("operation", selected);
    moveBack->SetMessage(back);
  }
  Listi::SetViewVisible(cancelWaiting, row.waiting);
  cancelWaiting->SetEnabled(row.waiting);
  if (row.waiting) {
    auto *cancel = new BMessage(kCancelWaiting);
    cancel->AddInt64("operation", selected);
    cancelWaiting->SetMessage(cancel);
  }
  text->SetText(page.c_str());
  text->Select(0, 0);
  text->ScrollToSelection();
}
void JobResultsView::ClearFinished() {
  std::vector<int64> finished;
  for (int32 i = recent->CountItems() - 1; i >= 0; --i) {
    const auto id = static_cast<ResultItem *>(recent->ItemAt(i))->id;
    if (queue->HasUnreadReceipt(id))
      continue;
    if (id > 0)
      finished.push_back(id);
    Remove(id);
  }
  queue->ForgetReports(finished);
  Listi::SetViewVisible(recentGroup, recent->CountItems() > 0);
}
void JobResultsView::ShowNotice(const std::string& line) {
  const auto entry = Listi::TimestampedActivity(line);
  ShowReceipt(AddActivity(entry,0,"",line));
}
void JobResultsView::LoadSaved() {
  try {
    const auto paths = Listi::SavedCopyReports();
    std::string warning;
    for (auto it = paths.rbegin(); it != paths.rend(); ++it) {
      bool present = false;
      for (const auto &entry : rows) {
        const auto report = Report(entry.first);
        if (report && report->savedPath == *it) { present = true; break; }
      }
      if (present) continue;
      std::string title, summary;
      std::shared_ptr<Listi::JobReportStore> details;
      try {
        details = Listi::JobReportStore::OpenSnapshot(*it, title, summary, Listi::Leaf(*it) == "plan.sqlite" ? 1 : 0);
      } catch (const std::exception &error) {
        warning += std::string("\n") + error.what();
        continue;
      }
      const auto id = nextNotice--;
      auto *item = new ResultItem(id);
      auto &row = rows.emplace(id, Row{item,title,summary,"",true,false}).first->second;
      recent->AddItem(item,0);
      IndexJob(id,row);
      Label(row,title);
      Listi::SetViewVisible(recentGroup,true);
      saved.emplace(id, std::make_shared<OperationQueue::JobReport>(
          OperationQueue::JobReport{summary, std::move(details), *it}));
      clear->SetEnabled(true);
    }
    ShowNotice((paths.empty() ? "No saved job reports." :
                "Choose a saved job from the Job menu.") + warning);
  } catch (const std::exception &error) {
    ShowNotice(std::string("Cannot load saved copies: ") + error.what());
  }
}

void JobResultsView::PreviewRetry() {
  const auto report = Report(selected);
  if (!report || !previewRetry->IsEnabled()) return;
  Display();
  while (auto *item = retryNames->RemoveItem(int32(0))) delete item;
  const auto page = report->details->Page(first, kPageSize);
  std::string preview = "Retry preview: failed files on this report page only. Nothing has been queued.\n";
  for (const auto &row : page.outcomes) {
    if (row.status != "failed") continue;
    Listi::CopyRetry plan{row.source, row.destination, report->details->copyDestination,
                          report->details->RetryFor(row), report->details->copyFolder};
    preview += "\n" + row.source + "\n  Destination: " + row.destination + "\n  ";
    try {
      if (page.incomplete) throw std::runtime_error("Incomplete report.");
      plan.Check(true);
      preview += "Available to retry.\n";
      auto message = new BMessage(kChooseRetry);
      auto item = new BMenuItem(row.source.c_str(), message);
      retryNames->AddItem(item);
      item->SetTarget(this);
      candidates.push_back(std::move(plan));
    } catch (const std::exception &error) {
      preview += std::string("Not eligible: ") + error.what() + "\n";
    }
  }
  if (candidates.empty())
    preview += "\nNo eligible failed files on this page. Copied, skipped and unconfirmed entries are never retried.";
  else {
    retryNames->ItemAt(0)->SetMarked(true);
    retryField->Show();
    auto message = new BMessage(kConfirmRetry);
    message->AddInt64("preview", previewSerial);
    confirmRetry->SetMessage(message);
    confirmRetry->Show();
  }
  for (auto *button : {previewRetry, reviewRemainder, receipt}) Listi::SetViewVisible(button, false);
  cancelRetry->Show();
  previewRetry->SetEnabled(false);
  text->SetText(preview.c_str());
}
void JobResultsView::PreviewRemainder() {
  const auto report = Report(selected);
  if (!report) return;
  Display();
  try {
    auto preview = Listi::ReviewCopyRemainder(*report->details);
    candidates = std::move(preview.eligible);
    if (!candidates.empty())
      preview.description.insert(0, "Choose from the ready files on all report pages. Command-click to select files individually.\n\n");
    text->SetText(preview.description.c_str());
    text->Select(0, 0);
    text->ScrollToSelection();
    for (auto *button : {receipt, previewRetry, reviewRemainder, previous, next}) Listi::SetViewVisible(button, false);
    if (!candidates.empty()) {
      auto message = new BMessage(kConfirmRemainder);
      message->AddInt64("preview", previewSerial);
      confirmRetry->SetMessage(message);
      for (const auto &plan : candidates) {
        const auto label = Listi::DisplayPathBytes(plan.source);
        auto *item = new BStringItem(label.c_str());
        if (!remainderFiles->AddItem(item)) {
          delete item;
          throw std::runtime_error("Cannot show the complete list of ready files. Nothing queued.");
        }
      }
      Listi::SetViewVisible(remainderScroll, true);
      UpdateRemainderSelection();
      confirmRetry->Show();
    }
    cancelRetry->Show();
  } catch (const std::exception &error) {
    Display();
    text->SetText(error.what());
  }
}

void JobResultsView::UpdateRemainderSelection() {
  int32 count = 0;
  for (int32 i = 0; i < remainderFiles->CountItems(); ++i)
    count += remainderFiles->IsItemSelected(i);
  const auto label = count ? "Copy selected (" + std::to_string(count) + ")" : "Copy selected";
  confirmRetry->SetLabel(label.c_str());
  confirmRetry->SetEnabled(count > 0);
}

void JobResultsView::MessageReceived(BMessage *m) {
  switch (m->what) {
  case kFindRecent: FindRecent(); break;
  case kLoadSaved: LoadSaved(); break;
  case kPreviewRetry: PreviewRetry(); break;
  case kReviewRemainder: PreviewRemainder(); break;
  case kRemainderSelection:
    if (!remainderScroll->IsHidden()) UpdateRemainderSelection();
    break;
  case kConfirmRemainder: {
    if (m->GetInt64("preview", -1) != previewSerial || remainderScroll->IsHidden()) break;
    std::vector<Listi::CopyRetry> selection;
    for (int32 i = 0; i < remainderFiles->CountItems(); ++i) {
      if (remainderFiles->IsItemSelected(i))
        selection.push_back(candidates.at(i));
    }
    if (selection.empty()) break;
    try {
      const auto job = Listi::PrepareCopyRemainder(selection);
      const auto id = queue->Enqueue(job);
      Display();
      text->SetText(id ? (B_TRANSLATE("Queued ") + std::to_string(job.sources.size()) + " files as job #" +
                          std::to_string(id) + ". The original report is unchanged.").c_str()
                       : "Not queued. Review the remaining files again.");
    } catch (const std::exception &error) {
      Display();
      text->SetText((std::string("Not queued: ") + error.what()).c_str());
    }
    break;
  }
  case kCancelRetry: Display(); break;
  case kChooseRetry: break; // BPopUpMenu marks the chosen item.
  case kConfirmRetry: {
    auto index = retryNames->IndexOf(retryNames->FindMarked());
    if (m->GetInt64("preview", -1) != previewSerial || index < 0 ||
        size_t(index) >= candidates.size()) break;
    try {
      const auto id = queue->EnqueueRetry(candidates[index]);
      Display();
      text->SetText(("Queued separately as job #" + std::to_string(id) + ". The original report is unchanged.").c_str());
    } catch (const std::exception &error) {
      Display();
      text->SetText((std::string("Not queued: ") + error.what()).c_str());
    }
    break;
  }
  case kSaveReceipt:
    if (selected && selected == m->GetInt64("operation", 0)) {
      auto report = Report(selected);
      if (report && report->details->CanSaveReceipt())
        Listi::ShowCopyReceipt(report->details);
    }
    break;
  case kSelectReport:
    if (selected != m->GetInt64("operation", 0))
      ShowReceipt(m->GetInt64("operation", 0));
    break;
  case kCloseDetail:
    ShowRecent();
    break;
  case kClearFinished:
    ClearFinished();
    break;
  case kPreviousPage:
    if (!previous->IsHidden() && previous->IsEnabled()) {
      first -= kPageSize;
      Display();
    }
    break;
  case kNextPage:
    if (!next->IsHidden() && next->IsEnabled()) {
      first += kPageSize;
      Display();
    }
    break;
  case kMoveWaitingFront:
  case kMoveWaitingBack:
    if (selected > 0 && queueOrder->IsEnabled() && m->GetInt64("operation", 0) == selected) {
      const bool front = m->what == kMoveWaitingFront;
      const auto position = front ? Listi::QueuePosition::Front : Listi::QueuePosition::Back;
      switch (queue->ReorderWaitingCopy(selected, position)) {
        case Listi::QueueReorder::Moved:
          text->SetText(front
              ? B_TRANSLATE("Moved to the front of this window's waiting queue. Jobs on free destinations may still start first.")
              : B_TRANSLATE("Moved to the back of this window's waiting queue. Jobs on busy destinations may still have to wait."));
          break;
        case Listi::QueueReorder::AlreadyThere:
          text->SetText(front ? B_TRANSLATE("Already first in this window's waiting queue.")
                              : B_TRANSLATE("Already last in this window's waiting queue."));
          break;
        case Listi::QueueReorder::NotWaiting:
          queueOrder->SetEnabled(false);
          text->SetText(B_TRANSLATE("This copy is no longer waiting."));
          break;
      }
    }
    break;
  case kCancelWaiting:
    if (cancelWaiting->IsEnabled() && m->GetInt64("operation", 0) == selected &&
        queue->CancelWaiting(selected)) {
      cancelWaiting->SetEnabled(false);
      queueOrder->SetEnabled(false);
    }
    break;
  default:
    BGroupView::MessageReceived(m);
  }
}
