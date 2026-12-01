// SPDX-License-Identifier: MIT
#include "AdaptiveScrollView.h"
#include "JobResultsView.h"
#include "OperationQueue.h"
#include "ThemeTextView.h"
#include "VirtualFile.h"
#include <Button.h>
#include <LayoutBuilder.h>
#include "ViewVisibility.h"
#include <ListView.h>
#include <StringItem.h>
#include <StringView.h>
#include <algorithm>
#include <ctime>

namespace {
constexpr uint32 kSelectReport = 'jslr', kPreviousPage = 'jprp',
                 kNextPage = 'jnxp', kCancelWaiting = 'jcnw',
                 kClearFinished = 'jclr', kCloseDetail = 'jcld';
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
  void SelectionChanged() override {
    auto *item = static_cast<ResultItem *>(ItemAt(CurrentSelection()));
    if (item) {
      BMessage select(kSelectReport);
      select.AddInt64("operation", item->id);
      Messenger().SendMessage(&select, static_cast<BHandler *>(nullptr), 0);
    }
    BListView::SelectionChanged();
  }
};
}

std::string Listi::TimestampedActivity(const std::string &line) {
  const time_t now = std::time(nullptr);
  struct tm local;
  char timestamp[24] = "Time unavailable";
  if (localtime_r(&now, &local))
    std::strftime(timestamp, sizeof(timestamp), "%Y-%m-%d %H:%M:%S", &local);
  return std::string(timestamp) + "  " + line;
}

JobResultsView::JobResultsView(OperationQueue *owner)
    : BGroupView(B_VERTICAL, 3), queue(owner) {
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
  activeGroup = section("active jobs", "Active and queued", active, 42);
  recentGroup = section("recent events", "Recent activity", recent, 105);
  previous =
      new BButton("previous-results", "Previous", new BMessage(kPreviousPage));
  next = new BButton("next-results", "Next", new BMessage(kNextPage));
  cancelWaiting = new BButton("cancel-waiting", "Cancel queued job",
                              new BMessage(kCancelWaiting));
  clear = new BButton("clear-finished", "Clear finished",
                      new BMessage(kClearFinished));
  clear->SetToolTip(
      "Clear finished receipts, except those with an unread notice. Files are unchanged.");
  close =
      new BButton("close result", "Close details", new BMessage(kCloseDetail));
  text = new ThemeTextView("history", B_DOCUMENT_BACKGROUND_COLOR,
                           B_DOCUMENT_TEXT_COLOR);
  text->MakeEditable(false);
  text->MakeSelectable(true);
  text->SetWordWrap(true);
  auto scroll = new Listi::AdaptiveScrollView("history-scroll", text, false);
  scroll->SetExplicitMinSize(BSize(260, 85));
  scroll->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, 135));
  detailGroup = new BGroupView(B_VERTICAL, 2);
  BLayoutBuilder::Group<>(detailGroup)
      .Add(scroll)
      .AddGroup(B_HORIZONTAL, 4)
      .Add(previous)
      .Add(next)
      .Add(cancelWaiting)
      .AddGlue()
      .Add(close)
      .End();
  BLayoutBuilder::Group<>(recentGroup)
      .AddGroup(B_HORIZONTAL, 4)
      .AddGlue()
      .Add(clear)
      .End();
  BLayoutBuilder::Group<>(this, B_VERTICAL, 3)
      .Add(activeGroup)
      .Add(recentGroup)
      .Add(detailGroup);
  Display();
}
JobResultsView::~JobResultsView() {
  active->MakeEmpty();
  recent->MakeEmpty();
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
  active->SetTarget(this);
  recent->SetTarget(this);
  for (auto button : {previous, next, cancelWaiting, clear, close})
    button->SetTarget(this);
}
void JobResultsView::Label(Row &row, const std::string &label) {
  row.item->SetText(label.substr(0, label.find('\n')).c_str());
  auto *list = row.recent ? recent : active;
  BFont font;
  list->GetFont(&font);
  row.item->Update(list, &font);
  list->InvalidateItem(list->IndexOf(row.item));
}
void JobResultsView::Accepted(int64 id, const char *title) {
  if (rows.count(id))
    return;
  auto *item = new ResultItem(id);
  auto &row = rows.emplace(id, Row{item, "#" + std::to_string(id) + " " + title,
                                   "", "", false, true})
                  .first->second;
  active->AddItem(item);
  Label(row, "Queued: " + row.title);
  Listi::SetViewVisible(activeGroup, true);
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
  auto found = rows.find(event.GetInt64("operation", 0));
  if (found == rows.end() || found->second.recent)
    return;
  auto &row = found->second;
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
  recent->RemoveItem(found->second.item);
  delete found->second.item;
  rows.erase(found);
  if (selected == id)
    Select(0);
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
  selected = id;
  first = 0;
  if (!id || rows.at(id).recent)
    active->DeselectAll();
  if (!id || !rows.at(id).recent)
    recent->DeselectAll();
  Display();
}
void JobResultsView::Display() {
  Listi::SetViewVisible(detailGroup, selected != 0);
  if (!selected)
    return;
  const auto &row = rows.at(selected);
  std::string page = row.receipt.empty() ? row.item->Text() : row.receipt;
  bool hasPrevious = false, hasNext = false;
  if (auto report = queue->Report(selected)) {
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
      page += "\n" + Listi::OutcomeLabel(e.status) + ": " + e.source;
      if (!e.destination.empty())
        page += "\n  Destination: " + e.destination;
      if (!e.detail.empty())
        page += "\n  " + e.detail;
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
void JobResultsView::MessageReceived(BMessage *m) {
  switch (m->what) {
  case kSelectReport:
    if (selected != m->GetInt64("operation", 0))
      Select(m->GetInt64("operation", 0));
    break;
  case kCloseDetail:
    ShowRecent();
    break;
  case kClearFinished:
    ClearFinished();
    break;
  case kPreviousPage:
    if (previous->IsEnabled()) {
      first -= kPageSize;
      Display();
    }
    break;
  case kNextPage:
    if (next->IsEnabled()) {
      first += kPageSize;
      Display();
    }
    break;
  case kCancelWaiting:
    if (cancelWaiting->IsEnabled() && m->GetInt64("operation", 0) == selected &&
        queue->CancelWaiting(selected))
      cancelWaiting->SetEnabled(false);
    break;
  default:
    BGroupView::MessageReceived(m);
  }
}
