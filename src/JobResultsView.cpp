// SPDX-License-Identifier: MIT
#include "AdaptiveScrollView.h"
#include "JobResultsView.h"
#include "ChecksumManifestWindow.h"
#include "OperationQueue.h"
#include "ThemeTextView.h"
#include "VirtualFile.h"
#include <Button.h>
#include <LayoutBuilder.h>
#include <MenuField.h>
#include <MenuItem.h>
#include <PopUpMenu.h>
#include <ScrollView.h>
#include <algorithm>
#include <ctime>

namespace {
constexpr uint32 kSelectReport = 'jslr', kPreviousPage = 'jprp',
                 kNextPage = 'jnxp', kCancelWaiting = 'jcnw',
                 kClearFinished = 'jclr', kSaveReceipt = 'jrcp';
constexpr size_t kPageSize = Listi::JobReportStore::kPageSize;
constexpr size_t kActivityBytes = 65536;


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
  jobs = new BPopUpMenu("Recent activity");
  auto recent = new BMenuItem("Recent activity", new BMessage(kSelectReport));
  jobs->AddItem(recent);
  recent->SetMarked(true);
  auto field = new BMenuField("job-picker", "Job:", jobs);
  field->SetExplicitMinSize(BSize(140, B_SIZE_UNSET));
  field->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));
  previous =
      new BButton("previous-results", "Previous", new BMessage(kPreviousPage));
  next = new BButton("next-results", "Next", new BMessage(kNextPage));
  cancelWaiting = new BButton("cancel-waiting", "Cancel selected",
                              new BMessage(kCancelWaiting));
  cancelWaiting->SetToolTip("Remove the selected waiting job from the queue.");
  clear = new BButton("clear-finished", "Clear finished",
                      new BMessage(kClearFinished));
  clear->SetToolTip(
      ("Forget finished reports. This window keeps the newest " +
       std::to_string(OperationQueue::kFinishedReportLimit) +
       " finished jobs until it closes. Files and recovery records are not changed.").c_str());
  receipt = new BButton("save-copy-receipt", "Save copy receipt…", new BMessage(kSaveReceipt));
  clear->SetEnabled(false);
  text = new ThemeTextView("history", B_DOCUMENT_BACKGROUND_COLOR,
                           B_DOCUMENT_TEXT_COLOR);
  text->MakeEditable(false);
  text->MakeSelectable(true);
  text->SetWordWrap(true);
  auto scroll = new Listi::AdaptiveScrollView("history-scroll", text, false);
  scroll->SetExplicitMinSize(BSize(260, 85));
  scroll->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, 135));
  BLayoutBuilder::Group<>(this, B_VERTICAL, 3)
      .AddGroup(B_HORIZONTAL, 4)
      .Add(field)
      .Add(previous)
      .Add(next)
      .Add(cancelWaiting)
      .Add(clear)
      .Add(receipt)
      .End()
      .Add(scroll);
  Display();
}
void JobResultsView::AttachedToWindow() {
  BGroupView::AttachedToWindow();
  jobs->SetTargetForItems(this);
  for (auto button : {previous, next, cancelWaiting, clear, receipt})
    button->SetTarget(this);
}
void JobResultsView::Accepted(int64 id, const char *title) {
  if (rows.count(id))
    return;
  auto msg = new BMessage(kSelectReport);
  msg->AddInt64("operation", id);
  auto item = new BMenuItem("", msg);
  jobs->AddItem(item, 1);
  item->SetTarget(this);
  rows.emplace(id,
               Row{item, "#" + std::to_string(id) + " " + title, true, false});
  SetState(id, "Waiting", true);
}
void JobResultsView::SetState(int64 id, const char *state, bool waiting) {
  auto found = rows.find(id);
  if (found == rows.end())
    return;
  auto &row = found->second;
  row.item->SetLabel((row.title + " (" + state + ")").c_str());
  row.waiting = waiting;
  if (selected == id) {
    row.item->SetMarked(true);
    Display();
  }
}
void JobResultsView::Started(int64 id) { SetState(id, "Running", false); }

void JobResultsView::Finished(const BMessage &event) {
  const int64 id = event.GetInt64("operation", 0);
  auto found = rows.find(id);
  if (found != rows.end()) {
    found->second.finished = true;
    clear->SetEnabled(true);
  }
  SetState(id,
           event.GetBool("cancelled", false)  ? "Cancelled"
           : event.GetBool("complete", false) ? "Done"
                                              : "Review",
           false);
  std::string log = id ? "#" + std::to_string(id) + " " : "";
  if (const char *source = event.GetString("onlyFailedFile", nullptr))
    log += Listi::LocationLeaf(source) + ": ";
  log += event.GetString("result", "");
  if (const char *transfer = event.GetString("transferResult", nullptr))
    log += std::string("\n") + transfer;
  const char *source, *destination;
  if (event.FindString("retainedSource", &source) == B_OK &&
      event.FindString("retainedDestination", &destination) == B_OK)
    log += std::string("\nComplete copy kept at: ") + destination +
           "\nListi did not remove anything from the source: " + source;
  const char *error;
  for (int i = 0; event.FindString("error", i, &error) == B_OK; ++i)
    log += std::string("\n") + error;
  for (auto it = rows.begin(); it != rows.end();) {
    if (!it->second.finished || queue->Report(it->first)) {
      ++it;
      continue;
    }
    if (it->first == selected) {
      selected = 0;
      first = 0;
      jobs->ItemAt(0)->SetMarked(true);
    }
    jobs->RemoveItem(it->second.item);
    delete it->second.item;
    it = rows.erase(it);
  }
  PrependActivity(Listi::TimestampedActivity(log));
}
void JobResultsView::ShowNotice(const std::string &line) {
  selected = 0;
  first = 0;
  jobs->ItemAt(0)->SetMarked(true);
  PrependActivity(line);
}
void JobResultsView::PrependActivity(const std::string &line) {
  activity.insert(0, line + "\n");
  if (activity.size() > kActivityBytes) {
    size_t end = kActivityBytes;
    while ((uint8(activity[end]) & 0xc0) == 0x80)
      --end;
    activity.resize(end);
  }
  if (!selected)
    Display();
}
void JobResultsView::Display() {
  receipt->SetEnabled(false);
  previous->SetEnabled(false);
  next->SetEnabled(false);
  cancelWaiting->SetEnabled(false);
  if (!selected) {
    text->SetText(activity.c_str());
    text->Select(0, 0);
    text->ScrollToSelection();
    return;
  }
  const auto &row = rows.at(selected);
  std::string page = row.item->Label();
  if (auto report = queue->Report(selected)) {
    auto save = new BMessage(kSaveReceipt);
    save->AddInt64("operation", selected);
    receipt->SetMessage(save);
    receipt->SetEnabled(!report->details->copyDestination.empty());
    page += "\n" + report->summary + "\n";
    const auto details = report->details->Page(first, kPageSize);
    const size_t end = std::min(details.total, first + kPageSize);
    if (details.incomplete)
      page += "Some report details could not be stored or read.\n";
    if (details.total > kPageSize)
      page += "Showing " + std::to_string(first + 1) + " to " +
              std::to_string(end) + " of " + std::to_string(details.total) + "\n";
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
    previous->SetEnabled(first > 0);
    next->SetEnabled(end < details.total);
  } else if (row.waiting) {
    auto cancel = new BMessage(kCancelWaiting);
    cancel->AddInt64("operation", selected);
    cancelWaiting->SetMessage(cancel);
    cancelWaiting->SetEnabled(true);
  }
  text->SetText(page.c_str());
  text->Select(0, 0);
  text->ScrollToSelection();
}
void JobResultsView::ClearFinished() {
  std::vector<int64> finished;
  for (auto it = rows.begin(); it != rows.end();) {
    if (!it->second.finished) {
      ++it;
      continue;
    }
    if (it->first == selected) {
      selected = 0;
      first = 0;
      jobs->ItemAt(0)->SetMarked(true);
    }
    finished.push_back(it->first);
    jobs->RemoveItem(it->second.item);
    delete it->second.item;
    it = rows.erase(it);
  }
  queue->ForgetReports(finished);
  activity.clear();
  clear->SetEnabled(false);
  Display();
}
void JobResultsView::MessageReceived(BMessage *m) {
  switch (m->what) {
  case kSelectReport: {
    const int64 id = m->GetInt64("operation", 0);
    if (id && !rows.count(id))
      return;
    selected = id;
    first = 0;
    Display();
    break;
  }
  case kSaveReceipt:
    if (selected && selected == m->GetInt64("operation", 0)) {
      auto report = queue->Report(selected);
      if (report && !report->details->copyDestination.empty())
        Listi::ShowCopyReceipt(report->details);
    }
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
