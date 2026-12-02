// SPDX-License-Identifier: MIT
#include "AdaptiveScrollView.h"
#include "JobResultsView.h"
#include "DisplayPathBytes.h"
#include "ChecksumManifestWindow.h"
#include "OperationQueue.h"
#include "ThemeTextView.h"
#include "VirtualFile.h"
#include "ViewVisibility.h"
#include <Button.h>
#include <LayoutBuilder.h>
#include <MenuField.h>
#include <MenuItem.h>
#include <PopUpMenu.h>
#include <ScrollView.h>
#include <StringView.h>
#include <cstdio>
#include <algorithm>
#include <ctime>

namespace {
constexpr uint32 kSelectReport = 'jslr', kPreviousPage = 'jprp',
                 kNextPage = 'jnxp', kCancelWaiting = 'jcnw',
                 kClearFinished = 'jclr', kSaveReceipt = 'jrcp';
constexpr uint32 kLoadSaved = 'jlds', kPreviewRetry = 'jprr', kConfirmRetry = 'jcrr',
                 kCancelRetry = 'jcnr', kChooseRetry = 'jchr';
constexpr size_t kPageSize = Listi::JobReportStore::kPageSize;
constexpr size_t kActivityBytes = 65536;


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
    SetToolTip("Recent measured intervals, oldest to newest. Column height is relative to peak.");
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
  clear->SetToolTip("Clear this window's list. Saved copies and recovery records are not removed.");
  receipt = new BButton("save-copy-receipt", "Save copy receipt…", new BMessage(kSaveReceipt));
  loadSaved = new BButton("load-saved-copies", "Saved copies", new BMessage(kLoadSaved));
  previewRetry = new BButton("preview-retry", "Preview retry…", new BMessage(kPreviewRetry));
  confirmRetry = new BButton("confirm-retry", "Confirm retry", new BMessage(kConfirmRetry));
  cancelRetry = new BButton("cancel-retry", "Cancel", new BMessage(kCancelRetry));
  retryNames = new BPopUpMenu("Failed files");
  retryField = new BMenuField("retry-picker", "Retry file:", retryNames);
  clear->SetEnabled(false);
  text = new ThemeTextView("history", B_DOCUMENT_BACKGROUND_COLOR,
                           B_DOCUMENT_TEXT_COLOR);
  text->MakeEditable(false);
  text->MakeSelectable(true);
  text->SetWordWrap(true);
  auto scroll = new Listi::AdaptiveScrollView("history-scroll", text, false);
  scroll->SetExplicitMinSize(BSize(260, 85));
  scroll->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, 135));
  ratePanel = new BGroupView(B_VERTICAL, 1);
  destinationLabel = new BStringView("copy rate destination", "");
  destinationLabel->SetExplicitMinSize(BSize(0, B_SIZE_UNSET));
  destinationLabel->SetExplicitPreferredSize(BSize(180, B_SIZE_UNSET));
  destinationLabel->SetTruncation(B_TRUNCATE_MIDDLE);
  rateLabel = new BStringView("copy rate reading", "");
  rateGraph = new CopyRateGraph();
  BLayoutBuilder::Group<>(ratePanel)
      .Add(destinationLabel)
      .AddGroup(B_HORIZONTAL, 6).Add(rateLabel).Add(rateGraph).End();
  BLayoutBuilder::Group<>(this, B_VERTICAL, 3)
      .AddGroup(B_HORIZONTAL, 4)
      .Add(field)
      .Add(previous)
      .Add(next)
      .Add(cancelWaiting)
      .Add(clear)
      .End()
      .AddGroup(B_HORIZONTAL, 4)
      .Add(loadSaved).Add(receipt).Add(previewRetry).Add(retryField)
      .Add(confirmRetry).Add(cancelRetry).AddGlue()
      .End()
      .Add(ratePanel).Add(scroll);
  Display();
}
void JobResultsView::AttachedToWindow() {
  BGroupView::AttachedToWindow();
  jobs->SetTargetForItems(this);
  for (auto button : {previous, next, cancelWaiting, clear, receipt, loadSaved, previewRetry, cancelRetry, confirmRetry})
    button->SetTarget(this);
}
void JobResultsView::Accepted(int64 id, const char *title, bool deferred, const char *destination) {
  if (rows.count(id))
    return;
  auto msg = new BMessage(kSelectReport);
  msg->AddInt64("operation", id);
  auto item = new BMenuItem("", msg);
  jobs->AddItem(item, 1);
  item->SetTarget(this);
  rows.emplace(id,
               Row{item, "#" + std::to_string(id) + " " + title, true, false, destination, {}});
  if (deferred) {
    selected = id;
    first = 0;
  }
  SetState(id, deferred ? "Recording sources" : "Waiting", true);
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
bool JobResultsView::Unfinished(int64 id) const {
  const auto row = rows.find(id);
  return row != rows.end() && !row->second.finished;
}
void JobResultsView::Started(int64 id) { SetState(id, "Running", false); }

void JobResultsView::Finished(const BMessage &event) {
  UpdateRate(event.GetInt64("operation", 0), event);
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
  if (const char *source = event.GetString("onlyFailedFile", nullptr);
      source && !event.GetBool("ftpDownloadReport", false))
    log += Listi::DisplayPathBytes(Listi::LocationLeaf(source)) + ": ";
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
    if (!it->second.finished || Report(it->first)) {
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
std::shared_ptr<const OperationQueue::JobReport> JobResultsView::Report(int64 id) {
  auto found = saved.find(id);
  return found == saved.end() ? queue->Report(id) : found->second;
}
void JobResultsView::UpdateRate(int64 id, const BMessage &event) {
  const auto row = rows.find(id);
  if (row == rows.end() || row->second.finished) return;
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
  destinationLabel->SetText(destination.c_str());
  destinationLabel->SetToolTip(destination.c_str());
  const auto &rates = row->second.rates;
  Listi::SetViewVisible(rateGraph, rates.count != 0);
  if (!rates.count) {
    rateLabel->SetText("No transfer measured");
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

void JobResultsView::Display() {
  DisplayRate();
  ++previewSerial;
  candidates.clear();
  Listi::SetViewVisible(retryField, false);
  Listi::SetViewVisible(cancelRetry, false);
  Listi::SetViewVisible(confirmRetry, false);
  for (auto *button : {loadSaved, previewRetry, receipt}) Listi::SetViewVisible(button, true);
  previewRetry->SetEnabled(false);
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
  if (auto report = Report(selected)) {
    auto save = new BMessage(kSaveReceipt);
    save->AddInt64("operation", selected);
    receipt->SetMessage(save);
    receipt->SetEnabled(report->details->CanSaveReceipt());
    previewRetry->SetEnabled(report->details->CanPreviewRetry());
    const auto &outcomes = report->details->CopyOutcomeSummary();
    if (!outcomes.empty()) page += "\n" + outcomes;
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
  saved.clear();
  queue->ForgetReports(finished);
  activity.clear();
  clear->SetEnabled(false);
  Display();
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
        details = Listi::JobReportStore::OpenSnapshot(*it, title, summary);
      } catch (const std::exception &error) {
        warning += std::string("\n") + error.what();
        continue;
      }
      const auto id = nextSavedId--;
      auto message = new BMessage(kSelectReport);
      message->AddInt64("operation", id);
      auto item = new BMenuItem(title.c_str(), message);
      jobs->AddItem(item, 1);
      item->SetTarget(this);
      rows.emplace(id, Row{item, title, false, true, {}, {}});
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
  for (auto *button : {loadSaved, previewRetry, receipt}) Listi::SetViewVisible(button, false);
  cancelRetry->Show();
  previewRetry->SetEnabled(false);
  text->SetText(preview.c_str());
}
void JobResultsView::MessageReceived(BMessage *m) {
  switch (m->what) {
  case kLoadSaved: LoadSaved(); break;
  case kPreviewRetry: PreviewRetry(); break;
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
      auto report = Report(selected);
      if (report && report->details->CanSaveReceipt())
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
