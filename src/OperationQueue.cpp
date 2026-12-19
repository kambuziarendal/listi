// SPDX-License-Identifier: MIT
#include "OperationQueue.h"
#include "RemoteDeletePlan.h"
#include "OperationFeedbackWindow.h"
#include "ApplicationServices.h"
#include "BulkRename.h"
#include <Beep.h>
#include "DeferredCopy.h"
#include "DestinationResourceQueue.h"
#include <DiskDeviceRoster.h>
#include <VolumeRoster.h>
#include <Volume.h>
#include "DisplayPathBytes.h"
#include "CopyRulePreview.h"
#include "CopyTiming.h"
#include "CopyRate.h"
#include "CopyReportHistory.h"
#include "ComparedCopyJob.h"
#include "UnavailableVolume.h"
#include "JobResultsView.h"
#include "AdaptiveScrollView.h"
#include "ScrollableForm.h"
#include "Utf8Prefix.h"
#include <StringForSize.h>
#include <map>
#include "ArchivePasswords.h"
#include "ArchiveBackend.h"
#include "VirtualFile.h"
#include "ViewVisibility.h"
#include "WrappedLabel.h"
#include "WindowOverview.h"
#include <private/interface/WindowStack.h>
#include <Application.h>
#include <Autolock.h>
#include <Button.h>
#include <CheckBox.h>
#include <MessageRunner.h>
#include <MenuBar.h>
#include <MenuItem.h>
#include <GroupView.h>
#include <GroupLayout.h>
#include <LayoutBuilder.h>
#include <StatusBar.h>
#include <StringView.h>
#include <Window.h>
#include <algorithm>
#include <cstdio>
#include <ctime>
#include <cstring>
#include <limits>
#include <optional>
#include <set>
#include <sys/stat.h>
#include <Catalog.h>

#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "OperationQueue"

namespace {
constexpr uint32 kRefreshAttention = 'jatt';
constexpr uint32 kOperationInfo = 'join';
constexpr uint32 kOpenAttention = 'joat';
constexpr uint32 kDismissOperationInfo = 'joix';
constexpr uint32 kCancelAll = 'jcab', kJobAccepted = 'jacp', kAwaitReconnect = 'awrc',
                 kJobOrderChanged = 'jord', kReconnectQueued = 'jrcq', kDismissError = 'jder', kPreviewIdentical = 'jpvi', kPreviewNewer = 'jpvn',
                 kPreviewSize = 'jpvs', kApplyCopyRule = 'japr';

bool IsOrdinaryLocalCopy(const Listi::Job &job) {
  return job.action == Listi::Action::Copy && !job.copyForArchiveMove &&
      !job.adapterStage && job.expectedDestination.device >= 0 &&
      !Listi::IsVirtual(job.destination) &&
      std::none_of(job.sources.begin(), job.sources.end(),
                   [](const auto &path) { return Listi::IsVirtual(path); });
}

void AddRates(BMessage &update, const Listi::CopyRateHistory &history) {
  for (size_t i = 0; i < history.count; ++i)
    update.AddDouble("copyRate", history.values[i]);
}

// Show up to three complete job rows before the viewport needs scrolling.
class QueueScroll : public Listi::ScrollableForm {
public:
  explicit QueueScroll(BGroupView *rows) : ScrollableForm(rows), rows(rows) {}
  BSize MinSize() override {
    auto size = ScrollableForm::MinSize();
    auto *row = rows->ChildAt(0);
    if (row) {
      const int32 count = std::min<int32>(3, rows->CountChildren());
      size.height = std::max(size.height, count * (row->MinSize().height + 1)
          + (count - 1) * rows->GroupLayout()->Spacing());
    }
    return size;
  }
private:
  BGroupView *rows;
};

class ConflictSizeMenuBar : public BMenuBar {
public:
  ConflictSizeMenuBar() : BMenuBar("preview size menu") {}

  void AttachedToWindow() override {
    auto *previous = Window()->KeyMenuBar();
    BMenuBar::AttachedToWindow();
    // When docked, leave keyboard navigation with the file manager's menu.
    // In a standalone Operations window this can be the only menu bar.
    if (previous)
      Window()->SetKeyMenuBar(previous);
  }
};

void RequireAvailableEndpoints(const Listi::Job &job, bool resolveLinks = false) {
  const auto requireAvailable = [resolveLinks](const std::string &path) {
    auto &volumes = Listi::InterruptedVolumes();
    if (resolveLinks ? volumes.ContainsResolved(path) : volumes.Contains(path))
      throw std::runtime_error(path + ": " + Listi::kUnavailableVolumeText);
  };
  if (job.localHistory) {
    for (const auto &row : job.localHistory->rows) {
      if (Listi::InterruptedVolumes().ContainsDevice(row.sourceParent.device))
        throw std::runtime_error(row.source + ": " + Listi::kUnavailableVolumeText);
      if (Listi::InterruptedVolumes().ContainsDevice(row.targetParent.device))
        throw std::runtime_error(row.target + ": " + Listi::kUnavailableVolumeText);
    }
  }
  requireAvailable(job.destination);
  requireAvailable(job.destinationFolder);
  requireAvailable(job.archivePath);
  for (const auto &entry : job.restoreTargets)
    requireAvailable(entry.second.path);
  for (const auto &source : job.sources)
    requireAvailable(source);
  if (job.localHistory)
    for (const auto &row : job.localHistory->rows)
      requireAvailable(row.target);
}

std::shared_ptr<Listi::JobReportStore> NewJobReport(const Listi::Job &job, bool copyReceipt) {
  // A move replay can return each file to a different folder. Report the
  // worker's exact rows, not the ordinary Move report's common-folder plan.
  return job.localHistory ? std::make_shared<Listi::JobReportStore>()
                          : Listi::JobReportStore::ForJob(job, copyReceipt);
}

uint64_t EstimateBytes(const std::vector<std::string> &sources,
                       const std::function<bool()> &proceed) {
  uint64_t total = 0;
  for (const auto &source : sources) {
    struct stat st;
    if (Listi::IsVirtual(source) || !proceed() ||
        Listi::InterruptedVolumes().Contains(source) || lstat(source.c_str(), &st) ||
        !S_ISREG(st.st_mode) || st.st_size < 0 ||
        uint64_t(st.st_size) > uint64_t(std::numeric_limits<int64_t>::max()) - total)
      return 0;
    total += st.st_size;
  }
  return total;
}
std::string DescribeFile(const std::string &path, int64_t size, time_t modified) {
  char date[64] = "unknown";
  struct tm local;
  if (localtime_r(&modified, &local))
    strftime(date, sizeof(date), "%Y-%m-%d %H:%M:%S", &local);
  return path + "  (" + std::to_string(size) + " bytes, modified " + date + ")";
}

const char *Verb(Listi::Action a) {
  switch (a) {
  case Listi::Action::CreateArchive:
    return B_TRANSLATE("Create archive");
  case Listi::Action::ExtractArchive:
    return B_TRANSLATE("Extract archive");
  case Listi::Action::EditArchive:
    return B_TRANSLATE("Update archive");
  case Listi::Action::MoveArchive:
    return B_TRANSLATE("Move archive entries");
  case Listi::Action::Copy:
    return B_TRANSLATE("Copy");
  case Listi::Action::ConvertText:
    return B_TRANSLATE("Convert text");
  case Listi::Action::ConvertImage:
    return B_TRANSLATE("Convert image");
  case Listi::Action::Move:
    return B_TRANSLATE("Move");
  case Listi::Action::Duplicate:
    return B_TRANSLATE("Duplicate");
  case Listi::Action::Link:
    return B_TRANSLATE("Create link");
  case Listi::Action::Trash:
    return B_TRANSLATE("Move to Trash");
  case Listi::Action::Restore:
    return B_TRANSLATE("Restore");
  case Listi::Action::Delete:
    return B_TRANSLATE("Delete");
  case Listi::Action::MakeFile:
    return B_TRANSLATE("Create file");
  case Listi::Action::Rename:
    return B_TRANSLATE("Rename");
  case Listi::Action::BulkRename:
    return B_TRANSLATE("Bulk rename");
  case Listi::Action::UndoBulkRename:
    return B_TRANSLATE("Undo bulk rename");
  default:
    return B_TRANSLATE("Create directory");
  }
}
const char *HistoryVerb(Listi::Action action, Listi::HistoryDirection direction) {
  if (direction == Listi::HistoryDirection::Forward)
    return Verb(action);
  const bool undo = direction == Listi::HistoryDirection::Undo;
  if (action == Listi::Action::UndoBulkRename)
    return undo ? "Undo bulk rename" : "Redo bulk rename";
  if (action == Listi::Action::Move)
    return undo ? "Undo move" : "Redo move";
  return undo ? "Undo rename" : "Redo rename";
}
// Compact receipts summarize the recorded result; the full paths, errors and
// recovery instructions remain in the selected job's report.
std::string FailureOutcome(const Listi::Job &job, const Listi::Result &result,
                           size_t errors, bool incomplete,
                           const std::string &source,
                           const std::vector<std::string> &reasons,
                           const std::string &renameRecovery) {
  std::string outcome = renameRecovery;
  const bool partial = result.completed || result.copiedInsteadOfMoved ||
                       result.NeedsRecoveryAttention();
  if (partial && outcome.empty()) {
    const char *unit = job.action == Listi::Action::Move   ? " moved"
                       : job.action == Listi::Action::Copy ? " copied"
                                                           : " completed";
    outcome = std::to_string(result.completed) + unit;
    if (result.copiedInsteadOfMoved)
      outcome += ", " + std::to_string(result.copiedInsteadOfMoved) +
                 " copied instead; originals retained";
    if (result.partialCopies)
      outcome +=
          ", " + std::to_string(result.partialCopies) + " partially copied";
    if (result.partialDeletions)
      outcome +=
          ", " + std::to_string(result.partialDeletions) + " partially deleted";
    if (result.unconfirmedDeletions)
      outcome += ", " + std::to_string(result.unconfirmedDeletions) +
                 " removals unconfirmed";
  }
  if (errors) {
    if (!outcome.empty())
      outcome += ", ";
    outcome += std::to_string(errors) + (errors == 1 ? " error" : " errors");
  }
  if (incomplete)
    outcome += outcome.empty() ? "incomplete report" : "; incomplete report";
  if (errors == 1 && !incomplete && reasons.size() == 1) {
    std::string reason = reasons.front();
    const std::string prefix = source + ": ";
    if (reason.compare(0, prefix.size(), prefix) == 0)
      reason.erase(0, prefix.size());
    const auto end = reason.find(". ");
    if (end != std::string::npos)
      reason.resize(end);
    const auto leaf = Listi::LocationLeaf(source);
    if (!source.empty() && source != leaf) {
      const auto repeated = reason.find(source);
      if (repeated != std::string::npos)
        reason.replace(repeated, source.size(), leaf);
    }
    if (!partial)
      outcome.clear();
    if (!outcome.empty())
      outcome += ": ";
    outcome += reason;
  }
  return outcome.empty() ? "needs review" : outcome;
}
} // namespace
class ProgressView : public BView {
  OperationQueue *owner;
  BStringView *title, *file, *summary;
  BStringView *queueHeading, *processed;
  BGroupView *queueRows;
  BView *queueScroll;
  BButton *fold;
  bool folded = false;
  int64 rowOperation = 0, rowTotal = 0, rowBytes = 0;
  std::map<int64, BStatusBar *> rowBars;

  void UpdateRunningBar() {
    auto row = rowBars.find(activeOperation);
    if (row == rowBars.end() || rowOperation != activeOperation) return;
    std::string state = "Running";
    {
      std::lock_guard<std::mutex> lock(owner->mutex);
      if (owner->cancel) state = "Cancelling";
      else if (owner->paused) state = "Paused";
      else if (choicesVisible) state = "Waiting for decision";
    }
    float fraction = 0;
    if (rowTotal > 0) {
      fraction = float(std::min(99.0, 100.0 * double(rowBytes) / double(rowTotal)));
      state += " · " + std::to_string(int(fraction)) + "%";
    }
    if (rowBytes > 0 && (expanded || rowTotal <= 0)) {
      char formatted[64];
      state += " · ";
      state += string_for_size(rowBytes, formatted, sizeof(formatted));
    }
    row->second->SetTo(fraction, state.c_str());
  }

  void RefreshQueue(bool namesChanged = false) {
    using Item = std::pair<int64, std::shared_ptr<const OperationQueue::RowNames>>;
    std::vector<Item> items;
    size_t waiting;
    {
      std::lock_guard<std::mutex> lock(owner->mutex);
      rowOperation = owner->runningOperation;
      if (rowOperation) items.emplace_back(rowOperation, owner->runningName);
      waiting = owner->jobs.size();
      for (const auto &job : owner->jobs) items.emplace_back(job.operation, job.displayName);
    }
    std::string heading = std::string(rowOperation ? "1 running" : "0 running")
                          + " · " + std::to_string(waiting) + " waiting";
    queueHeading->SetText(heading.c_str());
    Listi::SetViewVisible(fold, !items.empty());
    Listi::SetViewVisible(queueScroll, !folded && !items.empty());

    std::set<int64> live;
    for (size_t i = 0; i < items.size(); ++i) {
      const auto &[id, names] = items[i];
      live.insert(id);
      const bool added = !rowBars.count(id);
      if (added) {
        const auto key = "queue progress " + std::to_string(id);
        auto *progress = new BStatusBar(key.c_str());
        progress->SetMaxValue(100);
        progress->SetBarHeight(5);
        progress->SetTo(0, id == rowOperation ? "Running" : "Waiting");
        auto *name = new BStringView("job selection", names->brief.c_str());
        name->SetExplicitMinSize(BSize(0, B_SIZE_UNSET));
        name->SetExplicitPreferredSize(BSize(160, B_SIZE_UNSET));
        name->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));
        name->SetTruncation(B_TRUNCATE_END);
        auto *group = new BGroupView(B_HORIZONTAL, 8);
        progress->SetExplicitMinSize(BSize(140, B_SIZE_UNSET));
        group->AddChild(name);
        group->AddChild(progress);
        if (auto *first = static_cast<BGroupView *>(queueRows->ChildAt(0)))
          group->GroupLayout()->AlignLayoutWith(first->GroupLayout(), B_HORIZONTAL);
        queueRows->AddChild(group);
        rowBars.emplace(id, progress);
      }
      if (!added && !namesChanged) continue;
      auto *name = static_cast<BStringView *>(rowBars.at(id)->Parent()->ChildAt(0));
      const auto &text = expanded ? names->full : names->brief;
      name->SetText(text.substr(0, Listi::Utf8PrefixBytes(text, 180)).c_str());
      name->SetToolTip(expanded ? text.c_str() : nullptr);
    }
    for (auto it = rowBars.begin(); it != rowBars.end();) {
      if (live.count(it->first)) { ++it; continue; }
      auto *group = it->second->Parent();
      group->RemoveSelf();
      delete group;
      it = rowBars.erase(it);
    }
    // Show actual dispatch order in both presentations. Track rows by
    // operation ID; a priority change must not rebuild another job's row.
    std::vector<int64> order;
    order.reserve(items.size());
    for (size_t i = 0; i < items.size(); ++i) {
      const auto id = items[i].first;
      order.push_back(id);
      auto *group = rowBars.at(id)->Parent();
      if (queueRows->ChildAt(i) != group) {
        group->RemoveSelf();
        queueRows->GroupLayout()->AddView(int32(i), group);
      }
    }
    results->SetQueueOrder(order);
    const bool showLink = !rowOperation && hasCompletion && completedLink->Message();
    Listi::SetViewVisible(completedLink, showLink);
    Listi::SetViewVisible(title, !showLink && ((folded && rowOperation) || (!rowOperation && hasCompletion)));
    queueScroll->InvalidateLayout();
    UpdateRunningBar();
  }
  BStatusBar *bar;
  BButton *pause, *cancelButton, *cancelAllButton, *allWindows, *completedLink;
  enum class Severity { Info, Warning, Error, Decision };
  struct Notice {
    std::string entry;
    Severity severity;
    int64 operation, serial, request, row;
    std::string path;
    bool popupEligible, reviewed = false;
  };
  std::deque<Notice> unreadNotices;
  std::set<std::pair<int64, std::string>> dismissedErrors;
  bool hasCompletion = false;
  int64 attentionSerial = 0;
  friend class OperationQueue;

  void Record(Severity severity, const std::string &text, int64 operation = 0,
              const std::string &path = "", int64 request = 0, bool show = true,
              const std::string &details = "", const char *caption = nullptr,
              bool popupEligible = true) {
    const char *label = severity == Severity::Decision  ? "Decision: "
                        : severity == Severity::Error   ? "Error: "
                        : severity == Severity::Warning ? "Warning: "
                                                        : "Info: ";
    const auto prefix = Listi::TimestampedActivity(label);
    auto entry = prefix + text;
    // Both surfaces consume this event, including its original timestamp.
    // Keep the full local date in the receipt; use its clock time in the row
    // so the filename and outcome stay readable in narrow windows.
    const auto shortPrefix = prefix.size() > 19 && prefix[4] == '-' ? prefix.substr(11) : prefix;
    const auto row = results->AddActivity(entry, operation, details, shortPrefix + (caption ? caption : text));
    if (!show || (operation && severity != Severity::Decision &&
                  ErrorDismissed(operation, path.c_str())))
      return;
    if (operation && severity != Severity::Decision) {
      auto prior = std::find_if(
          unreadNotices.begin(), unreadNotices.end(), [&](const Notice &item) {
            return item.severity != Severity::Decision &&
                   item.operation == operation && item.path == path;
          });
      if (prior != unreadNotices.end())
        unreadNotices.erase(prior);
    }
    unreadNotices.push_front({std::move(entry), severity, operation,
                              ++attentionSerial, request, row, path, popupEligible});
  }
  BGroupView *choices, *decisionDetails;
  BCheckBox *repeat;
  BMenuBar *sizeRules;
  BButton *previewChoice, *previewNewer, *replaceChoice, *skipChoice, *keepChoice, *backupChoice, *abortChoice, *ftpServerChoice;
  void AddChoice(BButton *&button, const char *label, Listi::Decision decision) {
    auto message = new BMessage(kAnswer);
    message->AddInt32("decision", int(decision));
    button = new BButton(label, label, message);
    choices->GroupLayout()->AddView(button, 0.0f);
  }
  WrappedLabel *comparison[3];
  BView *details;
  BButton *detailsButton;
  bool expanded = false;
  bool choicesVisible = false;
  bool cancelling = false, singleRename = false;
  int64 lastFinished = 0;
  int64 conflictRequest = 0, activeOperation = 0, lastStarted = 0;
  bool hasByteEstimate = false;
  void ShowChoices(bool show) {
    if (show == choicesVisible)
      return;
    if (!show) {
      auto decision = std::find_if(
          unreadNotices.begin(), unreadNotices.end(), [&](const Notice &item) {
            return item.severity == Severity::Decision &&
                   item.request == conflictRequest;
          });
      if (decision != unreadNotices.end())
        unreadNotices.erase(decision);
    }
    choicesVisible = show;
    Listi::SetViewVisible(cancelButton, activeOperation && !show);
    Listi::SetViewVisible(summary, show);
    UpdateRunningBar();
    if (!show) {
      Listi::SetViewVisible(repeat, false);
      for (auto line : comparison) Listi::SetViewVisible(line, false);
      Listi::SetViewVisible(previewChoice, false);
      Listi::SetViewVisible(previewNewer, false);
      Listi::SetViewVisible(sizeRules, false);
    }
    Listi::SetViewVisible(choices, show);
    Listi::SetViewVisible(decisionDetails, show);
  }
  JobResultsView *results;

public:
  ProgressView(OperationQueue *o, const BMessenger &browser)
      : BView("operations", B_WILL_DRAW | B_SUPPORTS_LAYOUT), owner(o) {
    SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
    title = new BStringView("operation", B_TRANSLATE("No queued operations"));
    title->SetFont(be_bold_font);
    completedLink = new BButton("open completed copy destination", "", nullptr);
    completedLink->SetFlat(true);
    completedLink->SetExplicitMinSize(BSize(0, B_SIZE_UNSET));
    completedLink->SetExplicitPreferredSize(BSize(180, B_SIZE_UNSET));
    completedLink->Hide();
    file = new BStringView("current-file", "");
    file->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));
    file->SetExplicitMinSize(BSize(0, B_SIZE_UNSET));
    file->SetTruncation(B_TRUNCATE_MIDDLE);
    summary = new BStringView("summary", B_TRANSLATE("Ready"));
    summary->SetExplicitMinSize(BSize(180, B_SIZE_UNSET));
    summary->SetTruncation(B_TRUNCATE_MIDDLE);
    title->SetExplicitMinSize(BSize(140, B_SIZE_UNSET));
    title->SetTruncation(B_TRUNCATE_END);
    bar = new BStatusBar("progress");
    bar->SetBarColor(tint_color(ui_color(B_STATUS_BAR_COLOR), 1.2));
    bar->SetBarHeight(4);
    pause = new BButton("pause", B_TRANSLATE("Pause"), new BMessage(kPause));
    cancelButton =
        new BButton("cancel-job", B_TRANSLATE("Cancel job"), new BMessage(kAbort));
    cancelAllButton =
        new BButton("cancel-all", B_TRANSLATE("Cancel all"), new BMessage(kCancelAll));
    pause->SetEnabled(false);
    cancelButton->SetEnabled(false);
    pause->Hide();
    cancelButton->Hide();
    cancelAllButton->SetEnabled(false);
    file->Hide();
    bar->Hide();
    choices = new BGroupView(B_HORIZONTAL, 6);
    previewChoice = new BButton("preview identical conflicts", B_TRANSLATE("Preview identical files…"), new BMessage(kPreviewIdentical));
    previewNewer = new BButton("preview newer destinations", B_TRANSLATE("Preview newer destinations…"), new BMessage(kPreviewNewer));
    sizeRules = new ConflictSizeMenuBar();
    auto *sizeMenu = new BMenu(B_TRANSLATE("Preview by size"));
    for (bool smaller : {false, true}) {
      auto *message = new BMessage(kPreviewSize);
      message->AddBool("smaller", smaller);
      sizeMenu->AddItem(new BMenuItem(smaller ? "Destination smaller than source…"
                                              : "Destination larger than source…", message));
    }
    sizeRules->AddItem(sizeMenu);
    AddChoice(ftpServerChoice, "Server name (keep both)", Listi::Decision::FtpServerName);
    AddChoice(backupChoice, "Back up and replace", Listi::Decision::BackupReplace);
    AddChoice(keepChoice, "Keep both", Listi::Decision::KeepBoth);
    AddChoice(skipChoice, "Skip", Listi::Decision::Skip);
    AddChoice(replaceChoice, "Replace", Listi::Decision::Replace);
    AddChoice(abortChoice, "Abort", Listi::Decision::Abort);
    BLayoutBuilder::Group<>(choices).AddGlue();
    repeat = new BCheckBox("repeat-conflict", B_TRANSLATE("Repeat Replace or Skip for remaining conflicts"), nullptr);
    repeat->Hide();
    choices->Hide();
    cancelButton->SetToolTip(B_TRANSLATE("Stops this job. Completed work is kept."));
    cancelAllButton->SetToolTip(
        B_TRANSLATE("Stops the current and waiting jobs. Completed work is kept."));
    previewChoice->Hide();
    previewNewer->Hide();
    sizeRules->Hide();
    results = new JobResultsView(owner, browser);
    allWindows = new BButton("all windows jobs", B_TRANSLATE("Jobs in all windows…"),
                             new BMessage(Listi::kOpenLiveJobs));
    details = new BGroupView(B_VERTICAL, 5);
    processed = new BStringView("processed bytes", "");
    processed->Hide();
    for (auto &line : comparison) {
      line = new WrappedLabel("conflict-detail", "");
      line->Hide();
    }
    decisionDetails = new BGroupView("decision details", B_VERTICAL, 5);
    BLayoutBuilder::Group<>(decisionDetails)
        .Add(comparison[0]).Add(comparison[1]).Add(comparison[2])
        .AddGroup(B_HORIZONTAL, 4).Add(previewChoice).Add(previewNewer).Add(sizeRules).AddGlue().End()
        .Add(repeat);
    decisionDetails->Hide();
    BLayoutBuilder::Group<>(details, B_VERTICAL, 5)
        .Add(file).Add(processed).Add(bar).Add(decisionDetails)
        .Add(results)
        .AddGroup(B_HORIZONTAL)
        .Add(allWindows)
        .AddGlue()
        .Add(cancelAllButton)
        .End();
    details->Hide();
    detailsButton = new BButton("operation details", B_TRANSLATE("Show details"), new BMessage(kShowJobs));
    queueHeading = new BStringView("queue count", B_TRANSLATE("0 running · 0 waiting"));
    queueHeading->SetFont(be_bold_font);
    queueRows = new BGroupView("live queue rows", B_VERTICAL, 4);
    queueScroll = new QueueScroll(queueRows);
    queueScroll->SetName("queue order");

    queueScroll->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, 140));
    fold = new BButton("queue fold", B_TRANSLATE("Hide queue"), new BMessage('jqfd'));
    fold->Hide();
    queueScroll->Hide();
    BLayoutBuilder::Group<>(this, B_VERTICAL, 4)
        .SetInsets(8, 4, 8, 6)
        .AddGroup(B_HORIZONTAL, 6)
        .Add(queueHeading, 0).Add(pause, 0).Add(cancelButton, 0)
        .AddGlue().Add(fold, 0).Add(detailsButton, 0).End()
        .Add(queueScroll)
        .Add(title).Add(completedLink)
        .Add(summary)
        .Add(choices)
        .Add(details);
    summary->Hide();
    title->Hide();
    SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));
  }
  void AttachedToWindow() override {
    completedLink->SetTarget(owner->main);
    fold->SetTarget(this);
    previewChoice->SetTarget(this);
    previewNewer->SetTarget(this);
    sizeRules->SubmenuAt(0)->SetTargetForItems(this);
    pause->SetTarget(this);
    detailsButton->SetTarget(this);
    cancelButton->SetTarget(this);
    cancelAllButton->SetTarget(this);
    allWindows->SetTarget(owner->main);
    for (int32 i = 0; i < choices->CountChildren(); ++i)
      if (auto button = dynamic_cast<BButton *>(choices->ChildAt(i)))
        button->SetTarget(this);
  }
  bool compact = false, visible = true, overviewRequested = false;
  void UpdateVisibility() {
    const bool show = !compact || overviewRequested || expanded || choicesVisible || activeOperation ||
                      owner->Busy() || hasCompletion || !unreadNotices.empty();
    if (visible == show)
      return;
    visible = show;
    if (show)
      BView::Show();
    else
      BView::Hide();
  }
  void SetCompact(bool value) {
    compact = value;
    UpdateVisibility();
  }
  void Expand(bool show) {
    if (expanded == show) {
      UpdateVisibility();
      return;
    }
    expanded = show;
    if (show)
      details->Show();
    else
      details->Hide();
    detailsButton->SetLabel(show ? B_TRANSLATE("Hide details") : B_TRANSLATE("Show details"));
    if (!show) repeat->SetValue(B_CONTROL_OFF);
    RefreshQueue(true);
    UpdateVisibility();
  }
  void Toggle() { Expand(!expanded); }
  bool WaitingForDecision() const { return choicesVisible; }
  bool HasActivity() const {
    return owner->Busy() || lastStarted || expanded || !unreadNotices.empty();
  }
  void Dismiss() {
    overviewRequested = false;
    if (choicesVisible) {
      owner->Answer(Listi::Decision::Abort, conflictRequest);
      ShowChoices(false);
    }
    Expand(false);
  }
  bool ErrorDismissed(int64 operation, const char *path = "") const {
    return dismissedErrors.count({operation, ""}) != 0 ||
           (*path && dismissedErrors.count({operation, path}) != 0);
  }
  void MessageReceived(BMessage *m) override {
    const bool wasWaiting = choicesVisible;
    switch (m->what) {
    case 'jqfd':
      folded = !folded;
      fold->SetLabel(folded ? B_TRANSLATE("Show queue") : B_TRANSLATE("Hide queue"));
      RefreshQueue();
      break;
    case kShowJobs:
      Toggle();
      break;
    case kFileProgress:
      if (m->GetInt32("state", 0) != 3 || (m->GetInt64("operation", 0) <= lastFinished && !results->Unfinished(m->GetInt64("operation", 0))))
        break;
      [[fallthrough]];
    case kFileErrorSelected: {
      const auto operation = m->GetInt64("operation", 0);
      const char *path = m->GetString("path", "");
      if (m->what == kFileErrorSelected && operation && *path)
        break; // A selected row is not a new operation event.
      if (const char *error = m->GetString("error", nullptr)) {
        if (operation &&
            (ErrorDismissed(operation, path) ||
             std::any_of(unreadNotices.begin(), unreadNotices.end(),
                         [&](const Notice &item) {
                           return item.operation == operation &&
                                  item.path == path;
                         })))
          break;
        Record(Severity::Error, error, operation, path, 0, true, "",
               m->GetString("caption", nullptr), m->what != kFileProgress);
      }
      break;
    }
    case kOperationInfo:
      Record(Severity::Info, m->GetString("text", ""), 0, "",
             m->GetInt64("openRequest", 0), true, "",
             m->GetString("caption", nullptr));
      break;
    case kDismissOperationInfo: {
      const auto request = m->GetInt64("openRequest", 0);
      const auto found = std::find_if(unreadNotices.begin(), unreadNotices.end(),
          [request](const Notice &notice) { return request && notice.severity == Severity::Info && notice.request == request; });
      if (found != unreadNotices.end()) {
        unreadNotices.erase(found);
      }
      break;
    }
    case kDismissError: {
      const auto serial = m->GetInt64("notice", -1);
      auto found = std::find_if(unreadNotices.begin(), unreadNotices.end(),
          [&](const Notice &notice) { return notice.serial == serial; });
      if (found != unreadNotices.end() && found->severity != Severity::Decision &&
          (found == unreadNotices.begin() || m->GetBool("popupDismiss", false))) {
        const auto operation = found->operation;
        const auto path = found->path;
        const bool jobError = found->severity == Severity::Error;
        const auto request = found->request;
        unreadNotices.erase(found);
        if (request) {
          BMessage dismissed(kOpenGuidanceDismissed);
          dismissed.AddInt64("openRequest", request);
          owner->Publish(dismissed);
        }
        if (operation && jobError) {
          dismissedErrors.emplace(operation, path);
          if (dismissedErrors.size() > 4096)
            dismissedErrors.erase(dismissedErrors.begin());
          unreadNotices.erase(
              std::remove_if(unreadNotices.begin(), unreadNotices.end(),
                             [&](const auto &error) {
                               return error.operation == operation &&
                                      (!m->GetBool("popupDismiss", false) || error.serial <= serial) &&
                                      (path.empty() || error.path == path);
                             }),
              unreadNotices.end());
          owner->NotifyErrorDismissed(operation, path.c_str());
        }
      }
      if (std::none_of(unreadNotices.begin(), unreadNotices.end(),
                       [](const Notice &notice) {
                         return notice.severity == Severity::Error;
                       }) &&
          !activeOperation && strcmp(title->Text(), "Needs attention") == 0) {
        title->SetText(B_TRANSLATE("Failure acknowledged"));
        title->SetToolTip(B_TRANSLATE("Failure acknowledged"));
      }
      break;
    }
    case kPause: {
      const auto operation = m->GetInt64("operation", 0);
      if (operation == activeOperation && owner->Pause(operation))
        pause->SetLabel(!strcmp(pause->Label(), "Pause") ? "Resume" : "Pause");
      UpdateRunningBar();
      break;
    }
    case kAbort:
    case kCancelAll: {
      const auto operation = m->GetInt64("operation", 0);
      if (!operation || operation != activeOperation ||
          !(m->what == kAbort ? owner->CancelOperation(operation)
                              : owner->Cancel(operation)))
        break;
      cancelling = true;
      pause->SetLabel(B_TRANSLATE("Pause"));
      pause->SetEnabled(false);
      cancelButton->SetEnabled(false);
      if (m->what == kCancelAll)
        cancelAllButton->SetEnabled(false);
      ShowChoices(false);
      UpdateRunningBar();
      summary->SetText(B_TRANSLATE("Cancelling. Finishing the current safe step..."));
      break;
    }
    case kPreviewSize:
      owner->PreviewCopyRule(m->GetInt64("request", -1), m->GetBool("smaller", false)
          ? Listi::CopyRule::DestinationSmaller : Listi::CopyRule::DestinationLarger);
      break;
    case kPreviewIdentical:
    case kPreviewNewer:
      owner->PreviewCopyRule(m->GetInt64("request", -1), m->what == kPreviewNewer
          ? Listi::CopyRule::DestinationNewer : Listi::CopyRule::Identical);
      break;
    case kApplyCopyRule:
      if (owner->ApplyCopyRule(m->GetInt64("request", -1), m->GetInt64("preview", -1), m->GetBool("keepBoth", false)))
        ShowChoices(false);
      break;
    case kAnswer: {
      auto decision = static_cast<Listi::Decision>(m->GetInt32("decision", 4));
      if (!m->GetBool("popupChoice", false) && !repeat->IsHidden() && repeat->Value() == B_CONTROL_ON) {
        if (decision == Listi::Decision::Replace)
          decision = Listi::Decision::ReplaceAll;
        else if (decision == Listi::Decision::Skip)
          decision = Listi::Decision::SkipAll;
      }
      if (owner->Answer(decision, m->GetInt64("request", -1)))
        ShowChoices(false);
      break;
    }
    case kConflict: {
      if (!activeOperation || cancelling ||
          m->GetInt64("operation", 0) != activeOperation)
        break;
      const auto request = m->GetInt64("request", -1);
      {
        std::lock_guard<std::mutex> lock(owner->mutex);
        if (request <= conflictRequest || request != owner->conflictSerial ||
            !owner->awaitingAnswer || owner->answer >= 0 || owner->cancel)
          break;
      }
      conflictRequest = request;
      for (int i = 0; i < 3; ++i) {
        const char *line = nullptr;
        bool present = m->FindString("detail", i, &line) == B_OK;
        if (present) {
          comparison[i]->SetMessage(line);
        }
        Listi::SetViewVisible(comparison[i], present);
      }
      const bool fat = m->GetBool("fat", false);
      const bool ftp = m->GetBool("ftpName", false);
      Listi::SetViewVisible(ftpServerChoice, ftp);
      const bool backup = m->GetBool("offerBackup", false);
      const bool confirmed = m->HasString("verifiedBackup");
      backupChoice->SetLabel(confirmed ? B_TRANSLATE("Publish replacement") : B_TRANSLATE("Back up and replace"));
      Listi::SetViewVisible(backupChoice, backup);
      const bool separate = m->GetBool("separateOnly", false);
      repeat->SetValue(B_CONTROL_OFF);
      repeat->SetLabel(separate ? B_TRANSLATE("Repeat Skip for remaining conflicts")
                                : B_TRANSLATE("Repeat Replace or Skip for remaining conflicts"));
      Listi::SetViewVisible(repeat, !singleRename && !fat && !ftp && !backup);
      Listi::SetViewVisible(replaceChoice, !separate && !ftp);
      Listi::SetViewVisible(keepChoice, !confirmed && !ftp && !fat && !m->GetBool("skipOnly", false) && m->HasString("detail"));
      Listi::SetViewVisible(skipChoice, !confirmed && !fat);
      replaceChoice->SetLabel(fat ? B_TRANSLATE("Copy without attributes") : B_TRANSLATE("Replace"));
      abortChoice->SetLabel(m->GetBool("fatMove", false) ? "Cancel move" : fat ? "Cancel copy" : "Abort");
      Listi::SetViewVisible(previewChoice, m->GetBool("copyRulePreview", false));
      Listi::SetViewVisible(previewNewer, m->GetBool("copyRulePreview", false));
      Listi::SetViewVisible(sizeRules, m->GetBool("copyRulePreview", false));
      auto bindRequest = [&](BInvoker *choice) {
        BMessage *answer = new BMessage(*choice->Message());
        answer->SetInt64("request", conflictRequest);
        choice->SetMessage(answer);
      };
      for (auto *button : {previewChoice, previewNewer, replaceChoice, skipChoice, keepChoice, backupChoice, abortChoice, ftpServerChoice})
        bindRequest(button);
      for (int32 i = 0; auto *item = sizeRules->SubmenuAt(0)->ItemAt(i); ++i)
        bindRequest(item);
      const char *conflictPath = m->GetString("path", "");
      const auto leaf = Listi::DisplayPathBytes(Listi::LocationLeaf(conflictPath));
      const auto question = confirmed ? "Backup verified. Publish the replacement for " + leaf + "?"
          : ftp ? "Upload " + leaf + " under a server-chosen name?"
          : m->GetBool("fatMove", false) ? std::string("Copy without attributes instead of moving? The original stays in place.")
          : fat ? std::string("Omit Haiku attributes for this job on this FAT volume?")
          : leaf + " already exists. What should Listi do?";
      summary->SetText(question.c_str());
      summary->SetToolTip(question.c_str());
      file->SetText(conflictPath);
      file->SetToolTip(conflictPath);
      std::string choiceDetails;
      const char *detail = nullptr;
      for (int32 i = 0; m->FindString("detail", i, &detail) == B_OK; ++i)
        choiceDetails += std::string("\n") + detail;
      const auto caption = "#" + std::to_string(activeOperation) + " " +
                           Listi::LocationLeaf(file->Text()) +
                           " · needs a response";
      Record(Severity::Decision,
             "#" + std::to_string(activeOperation) + " " + summary->Text() +
                 " " + file->Text(),
             activeOperation, file->Text(), conflictRequest, true,
             choiceDetails, caption.c_str());
      ShowChoices(true);

      break;
    }
    case kAwaitReconnect:
      results->AwaitReconnect(m->GetInt64("operation", 0));
      break;
    case kReconnectQueued:
      results->ReconnectQueued(m->GetInt64("operation", 0), *m);
      break;
    case kJobAccepted:
      results->Accepted(m->GetInt64("operation", 0), m->GetString("title", ""),
                        m->GetBool("deferred", false), m->GetString("rateDestination", ""),
                        m->GetBool("canReorder", false));
      break;
    case kJobUpdate: {
      const auto operation = m->GetInt64("operation", 0);
      if (m->GetBool("start", false)) {
        if (operation == activeOperation || !results->Unfinished(operation))
          break;
        lastStarted = activeOperation = operation;
        singleRename = m->GetBool("singleRename", false);
        results->Started(operation);
        hasCompletion = false;
        completedLink->SetMessage(nullptr);
        cancelling = false;
        ShowChoices(false);
        for (auto *button : {pause, cancelButton, cancelAllButton}) {
          auto message = new BMessage(button->Message()->what);
          message->AddInt64("operation", operation);
          button->SetMessage(message);
          button->SetEnabled(true);
        }
        Listi::SetViewVisible(pause, true);
        Listi::SetViewVisible(cancelButton, true);
        Listi::SetViewVisible(file, true);
        Listi::SetViewVisible(bar, false);
        Listi::SetViewVisible(processed, false);
        rowTotal = rowBytes = 0;
        hasByteEstimate = false;
        bar->Reset();
        bar->SetMaxValue(1);
        pause->SetLabel(B_TRANSLATE("Pause"));
        Listi::SetViewVisible(summary, false);
        summary->SetText(B_TRANSLATE("Working. You can keep browsing."));
      }
      if (!activeOperation || operation != activeOperation)
        break;
      results->UpdateRate(operation, *m);
      if (const char *label = m->GetString("title", nullptr)) {
        title->SetText(label);
        title->SetToolTip(label);
      }
      // Progress uses a different messenger from questions. An earlier file's
      // delayed update must not change the path the user is deciding about.
      if (const char *path = m->GetString("path", nullptr); path && !choicesVisible) {
        const auto displayPath = Listi::DisplayPathBytes(path);
        file->SetText(displayPath.c_str());
        file->SetToolTip(displayPath.c_str());
      }
      int64 total, bytes;
      if (m->FindInt64("total", &total) == B_OK) {
        rowTotal = total;
        hasByteEstimate = total > 0;
        Listi::SetViewVisible(bar, hasByteEstimate);
        bar->SetMaxValue(float(std::max<int64>(1, total)));
      }
      if (m->FindInt64("bytes", &bytes) == B_OK) {
        // Bytes can reach the estimate before publication or source cleanup.
        rowBytes = std::max<int64>(0, bytes);
        const float progress = std::min(float(bytes), 0.99f * bar->MaxValue());
        if (hasByteEstimate)
          bar->Update(progress - bar->CurrentValue());
        BString s;
        s << bytes << B_TRANSLATE(" bytes processed");
        processed->SetText(s.String());
        Listi::SetViewVisible(processed, bytes >= 0);
        if (hasByteEstimate)
          bar->SetToolTip(s);
        else if (!choicesVisible)
          file->SetToolTip(BString(file->Text()) << "\n" << s);
      }
      UpdateRunningBar();
      break;
    }
    case kJobDone: {
      const char *compactResult = m->GetString("compactResult", nullptr);
      BString s = m->GetString("result", "");
      const auto operation = m->GetInt64("operation", 0);
      // Acknowledging a file while this job is active never hides a later
      // failure for another file, or a separate error in the final report.
      const auto *onlyFailedFile = m->GetString("onlyFailedFile", "");
      const bool dismissed = ErrorDismissed(operation, onlyFailedFile);
      // Deferred work may finish after newer IDs. A live row takes precedence
      // over the high-water mark used to discard delayed progress.
      if (operation && !m->GetBool("beforeStart", false)) {
        if (operation <= lastFinished && !results->Unfinished(operation)) break;
        lastFinished = std::max(lastFinished, operation);
      }
      const bool activeDone = activeOperation && operation == activeOperation;
      if (activeDone) {
        if (m->GetBool("complete", false))
          bar->Update(bar->MaxValue() - bar->CurrentValue());
        summary->SetText(s);
      }
      results->Finished(*m);
      if (activeDone) {
        Listi::SetViewVisible(processed, false);
        ShowChoices(false);
        activeOperation = 0;
        pause->SetEnabled(false);
        cancelButton->SetEnabled(false);
        cancelAllButton->SetEnabled(false);
        Listi::SetViewVisible(pause, false);
        Listi::SetViewVisible(cancelButton, false);
        const char *transfer = m->GetString("transferResult", "");
        hasCompletion = true;
        if (*transfer) {
          file->SetText(transfer);
          file->SetToolTip(transfer);
        }
        Listi::SetViewVisible(file, *transfer && !compactResult);
        Listi::SetViewVisible(bar, false);
      }
      if (activeDone && compactResult) {
        BMessage destination;
        if (m->FindMessage("openDestination", &destination) == B_OK) {
          const auto hint = std::string(m->GetString("transferResult", compactResult)) +
              "\nOpen destination in a new tab: " +
              Listi::DisplayPathBytes(destination.GetString("path", ""));
          completedLink->SetMessage(new BMessage(destination));
          completedLink->SetLabel(compactResult);
          completedLink->SetToolTip(hint.c_str());
        } else {
          completedLink->SetMessage(nullptr);
        }
        title->SetText(compactResult);
        title->SetToolTip(m->GetString("transferResult", compactResult));
        Listi::SetViewVisible(summary, false);
      } else if (!activeOperation && !owner->Busy() && !compactResult) {
        hasCompletion = true;
        completedLink->SetMessage(nullptr);
        const char *label = !m->HasString("issue") ? m->GetString("briefResult",
            m->GetBool("cancelled", false) ? "Job cancelled" : "Queue finished") :
                            dismissed ? "Failure acknowledged" : "Needs attention";
        title->SetText(label);
        title->SetToolTip(label);
      }
      const bool failure = m->HasString("issue") || m->HasString("error") ||
                           m->GetBool("seriousResult", false);
      const bool warning =
          m->GetBool("warning", false) || m->HasString("retainedSource");
      const auto severity = failure   ? Severity::Error
                            : warning ? Severity::Warning
                                      : Severity::Info;
      std::string message =
          operation ? "#" + std::to_string(operation) + " " : "";
      if (const char *subject = m->GetString("subject", onlyFailedFile);
          *subject && !m->GetBool("ftpDownloadReport", false))
        message += Listi::LocationLeaf(subject) + ": ";
      message += s.String();
      if (const auto *error = m->GetString("error", nullptr))
        message += std::string("\n") + error;
      else if (const auto *issue = m->GetString("issue", nullptr))
        message += std::string("\n") + issue;
      if (const auto *source = m->GetString("retainedSource", nullptr))
        message += std::string("\nComplete copy kept at: ") +
                   m->GetString("retainedDestination", "") +
                   "\nListi did not remove anything from the source: " + source;
      std::string details;
      if (const auto *transfer = m->GetString("transferResult", nullptr))
        details += std::string("\n") + transfer;
      const char *error;
      for (int i = 1; m->FindString("error", i, &error) == B_OK; ++i)
        details += std::string("\n") + error;
      Record(severity, message, operation, onlyFailedFile, 0,
             failure || warning, details, m->GetString("caption", nullptr));
      break;
    }
    case B_COLORS_UPDATED:
      bar->SetBarColor(ui_color(B_STATUS_BAR_COLOR));
      BView::MessageReceived(m);
      break;
    default:
      BView::MessageReceived(m);
      break;
    }
    UpdateVisibility();
    // Popup controls run on their own looper. Let the owner refresh its mirror
    // from current state, rather than posting text that may already be stale.
    if (m->what == kDismissError || (wasWaiting && !choicesVisible)) {
      BMessage refresh(kRefreshAttention);
      owner->display.SendMessage(&refresh, (BHandler *)nullptr, 0);
    }
  }
};
namespace {
// Byte updates and selection errors keep targeting the owner's looper even
// while the live controls and their reports are moved to another window.
class OperationsDock : public BGroupView {
public:
  explicit OperationsDock(OperationQueue &queue)
      : BGroupView("operations dock", B_VERTICAL, 0), queue(queue) {}

  void MessageReceived(BMessage *message) override {
    if (message->what == kJobUpdate || message->what == kFileErrorSelected ||
        message->what == kRefreshAttention || message->what == kOpenAttention ||
        message->what == kDismissError || message->what == kDialogAction)
      queue.PresentEvent(*message);
    else
      BGroupView::MessageReceived(message);
  }

private:
  OperationQueue &queue;
};
} // namespace

class OperationWindow : public BWindow {
public:
  OperationWindow(BWindow *owner, ProgressView *view, BMessenger browser)
      : BWindow(BRect(0, 0, 775, 285), B_TRANSLATE("Listi operations"), B_TITLED_WINDOW,
                B_CLOSE_ON_ESCAPE | B_AUTO_UPDATE_SIZE_LIMITS, owner->Workspaces()),
        view(view), browser(browser) {
    restore = new BButton("restore browser", B_TRANSLATE("Show browser"), new BMessage(kRestoreCopyOwner));
    restore->SetTarget(browser);
    restore->Hide();
    BLayoutBuilder::Group<>(this, B_VERTICAL, 0)
        .AddGroup(B_HORIZONTAL).AddGlue().Add(restore).End().Add(view);
    GetLayout()->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNLIMITED));
    const auto minimum = GetLayout()->MinSize();
    ResizeTo(std::max(minimum.width, 44 * be_plain_font->Size()), minimum.height);
    CenterIn(owner->Frame());
    MoveOnScreen();
    AddShortcut('W', B_COMMAND_KEY, new BMessage(B_QUIT_REQUESTED));
  }

  void DispatchMessage(BMessage *message, BHandler *target) override {
    // Application shutdown calls QuitRequested directly and must not be
    // vetoed by the behavior of the title-bar close button.
    if (message->what == B_QUIT_REQUESTED && target == this) {
      if (backgroundOwner) {
        BMessage restoreBrowser(kRestoreCopyOwner);
        restoreBrowser.AddBool("dismissOperations", true);
        browser.SendMessage(&restoreBrowser, static_cast<BHandler *>(nullptr), 0);
      } else {
        HidePresentation();
      }
      return;
    }
    BWindow::DispatchMessage(message, target);
  }

  bool SetOwnerBackgrounded(bool value) {
    if (backgroundOwner == value) return true;
    backgroundOwner = value;
    Listi::SetViewVisible(restore, value);
    if (value) {
      if (IsMinimized()) Minimize(false);
      if (IsHidden()) Show();
      if (IsHidden()) {
        backgroundOwner = false;
        Listi::SetViewVisible(restore, false);
        return false;
      }
      Activate();
    }
    return true;
  }

  void ShowInBackground() {
    if (!IsHidden() || IsMinimized())
      return;
    const uint32 flags = Flags();
    if (SetFlags(flags | B_AVOID_FRONT | B_AVOID_FOCUS) != B_OK)
      return;
    Show();
    Sync();
    SetFlags(flags);
  }

  void HidePresentation() {
    // Closing the presentation never cancels work or loses its reports;
    // keep a decision visible until it is explicitly answered.
    if (!backgroundOwner && !view->WaitingForDecision() && !IsHidden())
      Hide();
  }

private:
  ProgressView *view;
  BMessenger browser;
  BButton *restore;
  bool backgroundOwner = false;
};

OperationQueue::OperationQueue(BMessenger m)
    : dock(new OperationsDock(*this)), view(new ProgressView(this, m)), main(m) {
  dock->GroupLayout()->AddView(view);
  attentionRow = new BGroupView("operation attention", B_HORIZONTAL, 8);
  attentionText = new WrappedLabel("operation attention text", "");
  attentionRow->GroupLayout()->SetInsets(8, 4, 8, 4);
  attentionOpen = new BButton("open operation details", B_TRANSLATE("Open operations"),
                              new BMessage(kOpenAttention));
  attentionDismiss =
      new BButton("dismiss action notice", B_TRANSLATE("Dismiss notice"), nullptr);
  attentionRow->AddChild(attentionText);
  attentionCorrect = new BButton("correct rename names", B_TRANSLATE("Correct names…"), nullptr);
  attentionRow->AddChild(attentionCorrect);
  attentionRow->AddChild(attentionOpen);
  attentionRow->AddChild(attentionDismiss);
  dock->AddChild(attentionRow);
  attentionRow->Hide();
}
BView *OperationQueue::View() { return dock; }
BView *OperationQueue::TakeAttentionView() {
  attentionRow->RemoveSelf();
  return attentionRow;
}
void OperationQueue::Start() {
  display = BMessenger(dock);
  attentionCorrect->SetTarget(main);
  attentionOpen->SetTarget(display);
  attentionDismiss->SetTarget(display);
  BMessage poll(kQueueWake);
  eventTimer.reset(new BMessageRunner(main, &poll, 250000));
  if (eventTimer->InitCheck() != B_OK)
    throw std::runtime_error("Cannot start operation result delivery.");
  thread = std::thread([this] { Loop(); });
}
OperationQueue::~OperationQueue() {
  eventTimer.reset();
  CloseFeedback();
  if (watchingMounts) BDiskDeviceRoster().StopWatching(main);
  std::deque<QueuedJob> discarded;
  {
    std::lock_guard<std::mutex> l(mutex);
    stopping = true;
    cancel = true;
    paused = false;
    discarded.swap(jobs);
    count -= discarded.size();
    Listi::DestinationResourceQueue::Instance().WakeDispatch();
  }
  changed.notify_all();
  for (const auto &queued : discarded)
    if (queued.job.archivePasswordToken)
      Listi::DiscardArchiveCreationPassword(queued.job.archivePasswordToken);
  if (thread.joinable())
    thread.join();
  if (popup && popup->Lock())
    popup->Quit();
}
void OperationQueue::SetCompact(bool value) {
  compact = value;
  if (!popup)
    view->SetCompact(value);
}
void OperationQueue::SetSeparateWindow(bool value) {
  if (value == (popup != nullptr))
    return;
  if (value) {
    const bool show = view->HasActivity();
    view->RemoveSelf();
    view->SetCompact(false);
    view->results->SetDetached(true);
    popup = new OperationWindow(dock->Window(), view, main);
    RefreshAttention();
    if (show) {
      popup->Show();
    } else {
      popup->Run();
    }
    return;
  }

  if (popup->Lock()) {
    view->RemoveSelf();
    popup->Quit();
    popup = nullptr;
    view->results->SetDetached(false);
    dock->GroupLayout()->AddView(view);
    RefreshAttention();
    view->SetCompact(compact);
  }
}
bool OperationQueue::SetOwnerBackgrounded(bool value) {
  if (!popup) return !value;
  BAutolock lock(popup);
  return lock.IsLocked() && popup->SetOwnerBackgrounded(value);
}
Listi::CloseWork OperationQueue::WorkForWindowClose() {
  using Listi::CloseWork;
  std::lock_guard<std::mutex> lock(mutex);
  if ((runningOperation && runningDestinationResource < 0) ||
      std::any_of(jobs.begin(), jobs.end(),
                  [](const QueuedJob &job) { return job.destinationResource < 0; }))
    return CloseWork::Other;
  return runningOperation || !jobs.empty() ? CloseWork::LocalCopies : CloseWork::Idle;
}
int64 OperationQueue::PendingDecision(std::string *jobLabel) {
  std::lock_guard<std::mutex> lock(mutex);
  if (!awaitingAnswer || cancel || stopping || answer >= 0) return 0;
  if (jobLabel && runningName) *jobLabel = runningName->brief;
  return conflictSerial;
}
std::vector<Listi::LiveVolumeJob> OperationQueue::LiveVolumeJobs() {
  using State = Listi::LiveJobState;
  std::lock_guard<std::mutex> lock(mutex);
  std::vector<Listi::LiveVolumeJob> snapshot;
  if (runningOperation && runningDestinationResource >= 0) {
    const auto state = cancel ? State::Cancelling : paused ? State::Paused
        : awaitingAnswer && answer < 0 ? State::Decision : State::Running;
    snapshot.push_back({runningOperation, runningName->brief, runningDestination, state});
  }
  for (const auto &queued : jobs)
    if (queued.destinationResource >= 0)
      snapshot.push_back({queued.operation, queued.displayName->brief,
                          Listi::DisplayPathBytes(queued.job.destination), State::Queued});
  return snapshot;
}
bool OperationQueue::SelectLiveVolumeJob(int64 operation) {
  std::optional<BAutolock> lock;
  if (popup && !lock.emplace(popup).IsLocked())
    return false;
  // A displayed snapshot does not authorize navigating to a different job
  // after a finish, cancellation, or owner shutdown.
  if (!Listi::HasLiveVolumeJob(LiveVolumeJobs(), operation) ||
      !view->results->Unfinished(operation))
    return false;
  view->results->ShowReceipt(operation);
  view->Expand(true);
  return true;
}
void OperationQueue::Show(bool reviewSaved) {
  std::optional<BAutolock> lock;
  if (popup && !lock.emplace(popup).IsLocked())
    return;
  view->overviewRequested = !popup;
  if (reviewSaved) {
    view->Expand(true);
    view->results->LoadSaved();
  }
  view->UpdateVisibility();
  if (popup) {
    if (popup->IsHidden())
      popup->Show();
    popup->Activate();
  }
}
void OperationQueue::ShowDecision(int64 request) {
  if (!request || PendingDecision() != request) return;
  std::optional<BAutolock> lock;
  if (popup && !lock.emplace(popup).IsLocked()) return;
  if (view->WaitingForDecision() && view->conflictRequest == request &&
      feedbackSerial && feedback.LockTarget()) {
    auto *dialog = static_cast<BWindow *>(feedback.Target(nullptr));
    const uint32 workspaces = dialog->Workspaces();
    if (workspaces && !(workspaces & (uint32(1) << current_workspace()))) {
      for (uint32 i = 0; i < 32; ++i)
        if (workspaces & (uint32(1) << i)) { activate_workspace(i); break; }
    }
    if (dialog->IsMinimized()) dialog->Minimize(false);
    dialog->Activate();
    dialog->Unlock();
    return;
  }
  Show();
}

void OperationQueue::Collapse() {
  if (!popup) {
    view->Dismiss();
    return;
  }
  BAutolock lock(popup);
  if (lock.IsLocked())
    popup->HidePresentation();
}
void OperationQueue::ErrorInfo(const char *text, const char *caption) {
  BMessage error(kFileErrorSelected);
  error.AddString("error", text);
  if (caption)
    error.AddString("caption", caption);
  display.SendMessage(&error);
}
void OperationQueue::OpenGuidance(const char *text, int64 request,
                                  const char *caption) {
  BMessage guidance(kOperationInfo);
  guidance.AddString("text", text);
  if (caption)
    guidance.AddString("caption", caption);
  guidance.AddInt64("openRequest", request);
  PresentEvent(guidance);
}
void OperationQueue::DismissOpenGuidance(int64 request) {
  BMessage dismissed(kDismissOperationInfo);
  dismissed.AddInt64("openRequest", request);
  PresentEvent(dismissed);
}
bool OperationQueue::ErrorDismissed(int64 operation, const char *path) const {
  if (!popup)
    return view->ErrorDismissed(operation, path);
  BAutolock lock(popup);
  return lock.IsLocked() && view->ErrorDismissed(operation, path);
}
int64 OperationQueue::Enqueue(const Listi::Job &j) {
  try {
    RequireAvailableEndpoints(j);
    for (const auto &source : j.sources)
      if (Listi::IsVirtual(source))
        Listi::RequireConnection(source);
    if (Listi::IsVirtual(j.destination))
      Listi::RequireConnection(j.destination);
    if (Listi::IsVirtual(j.destinationFolder))
      Listi::RequireConnection(j.destinationFolder);
  } catch (const std::exception &error) {
    if (j.archivePasswordToken)
      Listi::DiscardArchiveCreationPassword(j.archivePasswordToken);
    ErrorInfo(error.what());
    return 0;
  }
  std::lock_guard<std::mutex> lock(mutex);
  return EnqueueLocked(j);
}
void OperationQueue::TakeRestartUndo() {
  std::lock_guard<std::mutex> guard(mutex);
  try {
    if (auto job = restartUndo.Take(SettingsPath("Listi_bulk_rename_inverse").String()))
      fileHistory.AdoptRestartUndo(std::move(*job));
  } catch (const std::exception &) {} // A missing or damaged inverse grants no action.
}
void OperationQueue::SaveRestartUndo() {
  std::lock_guard<std::mutex> guard(mutex);
  if (count || stopping || fileHistory.Next(Listi::HistoryDirection::Redo)) return;
  try {
    if (const auto *job = fileHistory.Next(Listi::HistoryDirection::Undo))
      restartUndo.Save(*job);
  } catch (const std::exception &) {} // Optional history never prevents closing.
}
bool OperationQueue::CanUndoFileAction() {
  std::lock_guard<std::mutex> lock(mutex);
  return !count && !stopping && fileHistory.Next(Listi::HistoryDirection::Undo);
}
bool OperationQueue::CanRedoFileAction() {
  std::lock_guard<std::mutex> lock(mutex);
  return !count && !stopping && fileHistory.Next(Listi::HistoryDirection::Redo);
}
bool OperationQueue::CanUndoBulkRename() {
  std::lock_guard<std::mutex> lock(mutex);
  if (count || stopping) return false;
  const auto *job = fileHistory.Next(Listi::HistoryDirection::Undo);
  return job && job->action == Listi::Action::UndoBulkRename;
}
std::string OperationQueue::FileHistoryLabel(bool redo, bool *partial, int64 *step) {
  std::lock_guard<std::mutex> lock(mutex);
  const auto direction = redo ? Listi::HistoryDirection::Redo : Listi::HistoryDirection::Undo;
  size_t total = 0;
  int64_t serial = 0;
  const auto *job = count || stopping ? nullptr : fileHistory.Next(direction, &total, &serial);
  const bool limited = job && job->sources.size() < total;
  if (partial) *partial = limited;
  if (step) *step = serial;
  if (!job)
    return {};
  std::string label = HistoryVerb(job->action, direction);
  label += ": ";
  label += job->sources.size() == 1 ? Listi::DisplayPathBytes(Listi::Leaf(job->sources.front()))
                                    : std::to_string(job->sources.size()) + " files";
  if (limited)
    label += " (" + std::to_string(job->sources.size()) + " of " + std::to_string(total) + " completed)";
  return label;
}
int64 OperationQueue::EnqueueHistory(Listi::HistoryDirection direction, int64 expectedStep, bool bulkOnly) {
  std::lock_guard<std::mutex> lock(mutex);
  if (count || stopping)
    return 0;
  int64_t serial = 0;
  const auto *job = fileHistory.Next(direction, nullptr, &serial);
  if (!job || (expectedStep && expectedStep != serial) || (bulkOnly && job->action != Listi::Action::UndoBulkRename))
    return 0;
  if (!job->localHistory)
    return EnqueueLocked(*job, {}, {}, direction);
  auto replay = *job;
  const auto &rows = replay.localHistory->rows;
  const auto &first = rows.front();
  const auto folder = Listi::ParentLocation(first.target);
  const bool sameTarget = std::all_of(rows.begin(), rows.end(), [&](const auto &row) {
    return row.targetParent.device == first.targetParent.device &&
           row.targetParent.inode == first.targetParent.inode && Listi::ParentLocation(row.target) == folder;
  });
  if (sameTarget) {
    replay.expectedDestination = first.targetParent;
    replay.destinationFolder = folder;
    replay.destination = replay.action == Listi::Action::Rename ? first.target : folder;
  }
  for (const auto &row : rows)
    replay.expectedSources.emplace(row.source, row.sourceIdentity);
  return EnqueueLocked(replay, {}, {}, direction);
}
int64 OperationQueue::EnqueueFileUndo(int64 expectedStep) {
  return EnqueueHistory(Listi::HistoryDirection::Undo, expectedStep);
}
int64 OperationQueue::EnqueueFileRedo(int64 expectedStep) {
  return EnqueueHistory(Listi::HistoryDirection::Redo, expectedStep);
}
int64 OperationQueue::EnqueueBulkRenameUndo() {
  return EnqueueHistory(Listi::HistoryDirection::Undo, 0, true);
}
int64 OperationQueue::EnqueueRetry(const Listi::CopyRetry &plan) {
  auto revision = plan.Check(true);
  auto job = plan.Prepare(revision);
  std::lock_guard<std::mutex> lock(mutex);
  return EnqueueLocked(job, revision);
}
void OperationQueue::DeferCopy(Listi::Job job) {
  if (!watchingMounts) {
    // The VFS mount event can precede the disk manager updating its inventory.
    if (BDiskDeviceRoster().StartWatching(main, B_DEVICE_REQUEST_MOUNTING | B_DEVICE_REQUEST_DEVICE_LIST) != B_OK)
      throw std::runtime_error("Cannot monitor backup disk mounts. No copy scheduled.");
    watchingMounts = true;
  }
  auto plan = std::make_shared<Listi::DeferredCopy>(job);
  std::lock_guard<std::mutex> lock(mutex);
  checkMounts = true;
  EnqueueLocked(job, {}, std::move(plan));
}
void OperationQueue::MountsChanged() {
  std::lock_guard<std::mutex> lock(mutex);
  if (std::any_of(jobs.begin(), jobs.end(), [](const QueuedJob &q) { return q.deferred && !q.reconnect.Ready(); })) {
    checkMounts = true;
    Listi::DestinationResourceQueue::Instance().WakeDispatch();
  }
}
int64 OperationQueue::EnqueueLocked(const Listi::Job &j, std::optional<struct stat> retry,
                                    std::shared_ptr<Listi::DeferredCopy> deferred,
                                    Listi::HistoryDirection direction) {
  const int64 operation = ++operationSerial;
  // Publish acceptance under the same lock as insertion so a fast worker or
  // a cancellation can never present the terminal event before the job exists.
  BMessage accepted(kJobAccepted);
  accepted.AddInt64("operation", operation);
  std::string title = retry ? "Retry copy" : HistoryVerb(j.action, direction);
  if (deferred) title = "Copy on reconnect to " + Listi::DisplayPathBytes(j.destination);
  const bool creation = j.action == Listi::Action::CreateArchive;
  const auto leaf = Listi::Leaf(creation || j.sources.empty() ? j.destination : j.sources.front());
  if (!leaf.empty()) {
    title += ": " + Listi::DisplayPathBytes(leaf);
    if (j.sources.size() > 1 && !creation)
      title += " (+" + std::to_string(j.sources.size() - 1) + ")";
  }
  if (Listi::JobReportStore::IsFtpToLocalCopy(j)) title = "FTP download";
  accepted.AddString("title", title.c_str());
  const bool ordinaryLocalCopy = IsOrdinaryLocalCopy(j);
  const bool canReorder = ordinaryLocalCopy && !deferred;
  if (canReorder) accepted.AddBool("canReorder", true);
  if (ordinaryLocalCopy) accepted.AddString("rateDestination", j.destination.c_str());
  if (deferred) accepted.AddBool("deferred", true);
  events.push_back(accepted);
  std::string names = retry ? "Retry copy" : HistoryVerb(j.action, direction);
  if (deferred) names += " (on reconnect)";
  if (j.sources.empty()) names += ": " + Listi::DisplayPathBytes(Listi::LocationLeaf(j.destination));
  auto brief = names;
  if (!j.sources.empty()) brief += ": " + Listi::DisplayPathBytes(Listi::LocationLeaf(j.sources.front()));
  if (j.sources.size() > 1) brief += " (+" + std::to_string(j.sources.size() - 1) + ")";
  for (size_t i = 0; i < j.sources.size(); ++i) {
    names += i ? ", " : ": ";
    names += Listi::DisplayPathBytes(Listi::LocationLeaf(j.sources[i]));
  }
  jobs.push_back({operation, j, retry, std::move(deferred), direction});
  jobs.back().displayName = std::make_shared<const RowNames>(RowNames{std::move(brief), std::move(names)});
  // Coordinate local copies and dedicated retries by frozen volume, including
  // different target folders or aliases. The worker rechecks the target.
  if (canReorder)
    jobs.back().destinationResource = j.expectedDestination.device;
  count++;
  Listi::DestinationResourceQueue::Instance().WakeDispatch();
  return operation;
}
bool OperationQueue::Pause(int64 operation) {
  {
    std::lock_guard<std::mutex> l(mutex);
    if (!operation || operation != runningOperation || cancel || stopping)
      return false;
    paused = !paused;
  }
  changed.notify_all();
  return true;
}
bool OperationQueue::CancelOperation(int64 operation) {
  return CancelOne(operation, false);
}
bool OperationQueue::CancelWaiting(int64 operation) {
  return CancelOne(operation, true);
}
Listi::QueueReorder OperationQueue::ReorderWaitingCopy(int64 operation, Listi::QueuePosition position) {
  Listi::QueueReorder result;
  {
    std::lock_guard<std::mutex> lock(mutex);
    if (!operation || stopping) return Listi::QueueReorder::NotWaiting;
    result = Listi::ReorderWaitingCopy(jobs, operation, position);
    if (result == Listi::QueueReorder::Moved)
      Listi::DestinationResourceQueue::Instance().WakeDispatch();
  }
  if (result == Listi::QueueReorder::Moved)
    Publish(BMessage(kJobOrderChanged));
  return result;
}
bool OperationQueue::CancelOne(int64 operation, bool waitingOnly) {
  QueuedJob discarded;
  {
    std::lock_guard<std::mutex> l(mutex);
    if (!operation || stopping)
      return false;
    if (operation == runningOperation) {
      if (cancel || waitingOnly)
        return false;
      cancel = true;
      paused = false;
    } else {
      const auto next =
          std::find_if(jobs.begin(), jobs.end(), [&](const QueuedJob &queued) {
            return queued.operation == operation;
          });
      if (next == jobs.end())
        return false;
      discarded = std::move(*next);
      jobs.erase(next);
      --count;
    }
  }
  if (discarded.operation)
    PublishCancelled(discarded);
  else
    changed.notify_all();
  return true;
}
bool OperationQueue::Cancel(int64 expectedOperation) {
  std::deque<QueuedJob> discarded;
  {
    std::lock_guard<std::mutex> l(mutex);
    if (stopping ||
        (expectedOperation && expectedOperation != runningOperation) ||
        ((!runningOperation || cancel) && jobs.empty()))
      return false;
    cancel = true;
    paused = false;
    discarded.swap(jobs);
    count -= discarded.size();
  }
  changed.notify_all();
  for (const auto &queued : discarded)
    PublishCancelled(queued);
  return true;
}
void OperationQueue::PublishCancelled(const QueuedJob &queued) {
  if (queued.job.archivePasswordToken)
    Listi::DiscardArchiveCreationPassword(queued.job.archivePasswordToken);
  BMessage done(kJobDone);
  done.AddInt64("operation", queued.operation);
  done.AddInt64("tag", queued.job.tag);
  done.AddBool("complete", false);
  done.AddBool("cancelled", true);
  done.AddBool("beforeStart", true);
  done.AddString("subject",
                 (queued.job.sources.empty() ? queued.job.destination
                                             : queued.job.sources.front())
                     .c_str());
  done.AddBool("idle", count.load() == 0);
  BString summary;
  summary << HistoryVerb(queued.job.action, queued.direction) << ": Cancelled before starting.";
  done.AddString("result", summary);
  auto details = NewJobReport(queued.job, false);
  // Keep the waiting selection pageable in this window. Never back up its
  // paths (including SQLite free pages) into the durable creation report.
  std::shared_ptr<Listi::JobReportStore> liveOnlyDetails;
  if (details->IsArchiveCreation())
    liveOnlyDetails = std::make_shared<Listi::JobReportStore>();
  auto &selection = liveOnlyDetails ? *liveOnlyDetails : *details;
  if (queued.job.remoteDeletePlan) {
    Listi::RemoteDelete::StopBeforeStart(queued.job, [&](const std::string &root, Listi::EntryOutcome row) {
      selection.WriteOutcome(row, false, root);
    });
  } else if (queued.job.localHistory) {
    for (const auto &row : queued.job.localHistory->rows)
      selection.WriteOutcome({row.source, row.target, "unprocessed", ""}, false);
  } else if (!details->IsLocalMove()) // Move selections already include the intended targets.
    for (const auto &path : queued.job.sources)
      selection.WriteOutcome({path, "", "unprocessed", ""}, false);
  if (queued.job.sources.empty() && !queued.job.destination.empty())
    selection.WriteOutcome({"", queued.job.destination, "unprocessed", ""}, false);
  Finish(done, std::move(details), std::move(liveOnlyDetails));
}
void OperationQueue::Finish(BMessage &done, std::shared_ptr<Listi::JobReportStore> details,
                            std::shared_ptr<Listi::JobReportStore> liveOnlyDetails) {
  if (details->IsFtpDownload()) {
    done.RemoveName("subject");
    done.RemoveName("caption");
    done.AddBool("ftpDownloadReport", true);
    done.AddString("saveCopyTitle", Listi::TimestampedActivity("FTP download").c_str());
    done.ReplaceString("result", details->FtpSummary(done.GetBool("cancelled", false)).c_str());
  }
  if (details->IsLocalMove()) {
    done.AddString("saveCopyTitle", Listi::TimestampedActivity(details->MoveTitle()).c_str());
    done.ReplaceString("result", details->MoveSummary(done.GetString("result", "")).c_str());
  }
  if (details->IsArchiveCreation()) {
    done.AddString("saveCopyTitle", Listi::TimestampedActivity(details->CreationTitle()).c_str());
    done.ReplaceString("result", details->CreationSummary(done.GetBool("cancelled", false),
                       done.GetBool("beforeStart", false)).c_str());
  }
  if (details->IsExtraction()) {
    done.AddString("saveCopyTitle", Listi::TimestampedActivity(details->ExtractionTitle()).c_str());
    done.ReplaceString("result", details->FinishExtraction(done.GetBool("cancelled", false),
                       done.GetBool("beforeStart", false)).c_str());
  }
  details->Seal();
  if (details->Incomplete() || details->HasUnconfirmedLocalCopy()) {
    done.RemoveName("confirmedCopy");
    done.RemoveName("openDestination");
  }
  std::string reportSummary = done.GetString("result", "");
  const char *source, *destination;
  if (done.FindString("retainedSource", &source) == B_OK &&
      done.FindString("retainedDestination", &destination) == B_OK)
    reportSummary += std::string("\nComplete copy retained at: ") + destination +
                     "\nSource left intact: " + source;
  std::string savedPath;
  if (done.HasString("saveCopyTitle")) {
    try {
      std::string warning;
      savedPath = Listi::SaveCopyReport(*details, done.GetString("saveCopyTitle", ""), reportSummary, warning, done.GetString("copyPlanDirectory", ""));
      if (!warning.empty()) {
        reportSummary += "\n" + warning;
        done.AddString("error", warning.c_str());
      }
    } catch (const std::exception &error) {
      const std::string notice = std::string("Copy report not confirmed saved: ") + error.what();
      reportSummary += "\n" + notice;
      done.AddString("error", notice.c_str());
    }
  }
  if (liveOnlyDetails) {
    liveOnlyDetails->Seal();
    details = std::move(liveOnlyDetails);
  }
  auto report = std::make_shared<JobReport>(
      JobReport{std::move(reportSummary), std::move(details), std::move(savedPath)});
  {
    std::lock_guard<std::mutex> lock(mutex);
    reports.emplace_back(done.GetInt64("operation", 0), std::move(report));
    if (reports.size() > kFinishedReportLimit) reports.pop_front();
  }
  Publish(done);
}
std::shared_ptr<const OperationQueue::JobReport>
OperationQueue::Report(int64 id) {
  std::lock_guard<std::mutex> lock(mutex);
  auto found = std::find_if(reports.begin(), reports.end(), [&](const auto &row) { return row.first == id; });
  return found == reports.end() ? nullptr : found->second;
}
void OperationQueue::ForgetReports(const std::vector<int64> &presented) {
  std::lock_guard<std::mutex> lock(mutex);
  reports.erase(std::remove_if(reports.begin(), reports.end(), [&](const auto &row) {
    return std::find(presented.begin(), presented.end(), row.first) != presented.end();
  }), reports.end());
}
void OperationQueue::Publish(const BMessage &done) {
  {
    std::lock_guard<std::mutex> lock(mutex);
    events.push_back(done);
  }
  BMessage wake(kQueueWake);
  main.SendMessage(&wake, (BHandler *)nullptr, 100000);
}
std::vector<BMessage> OperationQueue::TakeEvents(bool copyCompletionSound) {
  std::vector<BMessage> out;
  {
    std::lock_guard<std::mutex> lock(mutex);
    out.swap(events);
  }
  // Only the owning browser drains these events. Repainting or reopening a
  // report is not another completion. Sound service failures are non-fatal.
  if (copyCompletionSound)
    for (const auto &event : out)
      if (event.what == kJobDone && event.GetBool("confirmedCopy", false) &&
          !event.HasString("error"))
        beep();
  return out;
}
void OperationQueue::PresentEvent(BMessage &event) {
  // The browser receives all updates. In separate mode the popup looper
  // also needs to be locked before touching its controls or their state.
  std::optional<BAutolock> lock;
  if (popup && !lock.emplace(popup).IsLocked())
    return;
  if (event.what == kDialogAction) {
    BMessage action;
    if (event.IsSourceRemote() || !feedbackSerial ||
        event.GetInt64("notice", 0) != feedbackSerial ||
        event.FindMessage("action", &action) != B_OK)
      return;
    if (action.what == kCorrectBulkRename || action.what == kOpenAttention) {
      // Move focus to the explicitly requested UI, without acknowledging the
      // failure on the user's behalf. Its receipt remains available.
      auto found = std::find_if(view->unreadNotices.begin(), view->unreadNotices.end(),
          [&](const auto &notice) { return notice.serial == feedbackSerial; });
      if (found == view->unreadNotices.end() || found->severity == ProgressView::Severity::Decision)
        return;
      if (action.what == kOpenAttention && action.GetInt64("row", 0) != found->row) return;
      if (action.what == kCorrectBulkRename &&
          (!correctableRename || found->operation != correctableRename ||
           action.GetInt64("operation", 0) != found->operation)) return;
      found->reviewed = true;
      if (action.what == kCorrectBulkRename)
        main.SendMessage(&action, static_cast<BHandler *>(nullptr), 0);
      else
        PresentEvent(action);
    } else {
      switch (action.what) {
      case kDismissError:
        if (action.GetInt64("notice", 0) != feedbackSerial) return;
        action.SetBool("popupDismiss", true);
        break;
      case kPreviewSize: case kPreviewIdentical: case kPreviewNewer: case kAnswer:
        if (action.GetInt64("request", -1) != PendingDecision()) return;
        break;
      default:
        return;
      }
      view->MessageReceived(&action);
    }
    RefreshAttention();
    return;
  }
  if (event.what == kOpenAttention) {
    const int64 row = event.GetInt64("row", 0);
    view->results->ShowReceipt(row);
    view->Expand(true);
    Show();
    return;
  }
  if (event.what == kRefreshAttention) {
    RefreshAttention();
    return;
  }
  if (event.what == kJobOrderChanged) {
    view->RefreshQueue();
    return;
  }
  const auto previousStart = view->lastStarted;
  const auto previous = view->attentionSerial;
  view->MessageReceived(&event);
  if (event.what == kJobAccepted || event.what == kJobDone ||
      (event.what == kJobUpdate && event.GetBool("start", false)))
    view->RefreshQueue();
  if (popup && view->lastStarted != previousStart)
    popup->ShowInBackground();
  if (view->attentionSerial != previous || event.what == kDismissError || event.what == kDismissOperationInfo ||
      event.what == kJobDone ||
      (event.what == kJobUpdate && event.GetBool("start", false)))
    RefreshAttention();
  if (popup && !popupFeedback && view->attentionSerial != previous &&
      !view->unreadNotices.empty()) {
    const auto severity = view->unreadNotices.front().severity;
    if ((severity == ProgressView::Severity::Error ||
         severity == ProgressView::Severity::Decision) &&
        BWindowStack(popup).CountWindows() > 1) {
      view->results->ShowReceipt(view->unreadNotices.front().row);
      if (severity == ProgressView::Severity::Error) view->Expand(true);
      Show();
    }
  }
}

void OperationQueue::SetCorrectableRename(int64 operation) {
  if (correctableRename == operation)
    return;
  std::optional<BAutolock> lock;
  if (popup && !lock.emplace(popup).IsLocked())
    return;
  correctableRename = operation;
  RefreshAttention();
}

bool OperationQueue::OffersRenameCorrection(int64 operation) const {
  return operation && operation == correctableRename && !attentionCorrect->IsHidden(attentionCorrect);
}

void OperationQueue::SetPopupFeedback(bool value) {
  if (popupFeedback == value) return;
  std::optional<BAutolock> lock;
  if (popup && !lock.emplace(popup).IsLocked()) return;
  popupFeedback = value;
  feedbackFloor = view->attentionSerial;
  RefreshAttention();
}

void OperationQueue::CloseFeedback() {
  if (feedback.LockTarget()) {
    auto *window = static_cast<BWindow *>(feedback.Target(nullptr));
    window->Quit();
  }
  feedback = {};
  feedbackSerial = 0;
}

void OperationQueue::RefreshFeedback() {
  const auto &notices = view->unreadNotices;
  const auto pending = view->WaitingForDecision() ? PendingDecision() : 0;
  auto chosen = notices.end();
  if (popupFeedback && dock->Window() && display.IsValid()) {
    chosen = std::find_if(notices.begin(), notices.end(), [&](const auto &notice) {
      return pending && notice.severity == ProgressView::Severity::Decision && notice.request == pending;
    });
    if (chosen == notices.end()) {
      auto eligible = [&](const auto &notice) {
        return notice.serial > feedbackFloor && notice.popupEligible && !notice.reviewed &&
               (notice.severity == ProgressView::Severity::Error ||
                (notice.severity == ProgressView::Severity::Info && notice.request));
      };
      chosen = std::find_if(notices.begin(), notices.end(), [&](const auto &notice) {
        return notice.serial == feedbackSerial && eligible(notice);
      });
      if (chosen == notices.end())
        chosen = std::find_if(notices.begin(), notices.end(), eligible);
    }
  }
  const bool decision = chosen != notices.end() && chosen->severity == ProgressView::Severity::Decision;
  if (view->WaitingForDecision()) {
    Listi::SetViewVisible(view->choices, !decision);
    Listi::SetViewVisible(view->summary, !decision);
    Listi::SetViewVisible(view->decisionDetails, !decision);
  }
  if (chosen == notices.end()) {
    if (feedbackSerial) CloseFeedback();
    return;
  }
  const bool correct = !decision && chosen->operation && chosen->operation == correctableRename &&
                       chosen == notices.begin();
  if (feedbackSerial == chosen->serial && feedback.LockTarget()) {
    auto *dialog = static_cast<BWindow *>(feedback.Target(nullptr));
    if (auto *button = dialog->FindView("Correct names…"))
      Listi::SetViewVisible(button, correct);
    dialog->Unlock();
    return;
  }
  CloseFeedback();
  BMessage cancel(kDismissError);
  cancel.AddInt64("notice", chosen->serial);
  auto text = chosen->entry;
  if (decision) {
    cancel = *view->abortChoice->Message();
    for (auto *detail : view->comparison)
      if (!detail->IsHidden(detail)) text += std::string("\n") + detail->Text();
  }
  auto *anchor = dock->Window();
  if (anchor->IsHidden() && popup) anchor = popup;
  auto *dialog = new OperationFeedbackWindow(anchor, decision ? "Listi: Decision" : "Listi: Notice",
                                             text, display, chosen->serial, cancel);
  if (!decision && anchor != dock->Window()) dialog->AddToSubset(dock->Window());
  if (decision) {
    if (!view->repeat->IsHidden(view->repeat)) dialog->OfferRepeat(view->repeat->Label());
    for (auto *button : {view->previewChoice, view->previewNewer, view->ftpServerChoice,
                         view->backupChoice, view->keepChoice, view->skipChoice,
                         view->replaceChoice, view->abortChoice})
      if (!button->IsHidden(button))
        dialog->AddAction(button->Label(), *button->Message());
    if (!view->sizeRules->IsHidden(view->sizeRules)) {
      auto *menu = view->sizeRules->SubmenuAt(0);
      for (int32 i = 0; auto *item = menu->ItemAt(i); ++i)
        dialog->AddAction(item->Label(), *item->Message());
    }
  } else {
    BMessage open(kOpenAttention);
    open.AddInt64("row", chosen->row);
    dialog->AddAction("Open operations", open);
    if (chosen->operation) {
      BMessage retry(kCorrectBulkRename);
      retry.AddInt64("operation", chosen->operation);
      Listi::SetViewVisible(dialog->AddAction("Correct names…", retry), correct);
    }
    dialog->AddAction("Dismiss notice", cancel);
  }
  feedback = BMessenger(dialog);
  feedbackSerial = chosen->serial;
  dialog->Show();
}

void OperationQueue::RefreshAttention() {
  const bool hasNotice = !view->unreadNotices.empty();
  const bool decision = view->WaitingForDecision();
  const bool canCorrect = correctableRename && hasNotice && !decision &&
      view->unreadNotices.front().operation == correctableRename &&
      view->unreadNotices.front().severity == ProgressView::Severity::Error;
  Listi::SetViewVisible(attentionCorrect, canCorrect);
  if (canCorrect) {
    auto *correct = new BMessage(kCorrectBulkRename);
    correct->AddInt64("operation", correctableRename);
    attentionCorrect->SetMessage(correct);
  }
  RefreshFeedback();
  // Per-file failures stay in the history. In popup mode the final job
  // receipt, not every failed path plus that same receipt, notifies the user.
  const bool liveFileError = popupFeedback && hasNotice &&
      view->unreadNotices.front().severity == ProgressView::Severity::Error &&
      !view->unreadNotices.front().popupEligible && !view->unreadNotices.front().path.empty();
  Listi::SetViewVisible(attentionRow, (hasNotice || decision) && !feedbackSerial && !liveFileError);
  if (!hasNotice && !decision) {
    attentionText->SetMessage("");
    return;
  }
  auto *open = new BMessage(kOpenAttention);
  open->AddInt64("row", decision ? view->activeOperation
                                 : view->unreadNotices.front().row);
  attentionOpen->SetMessage(open);
  attentionText->SetMessage(hasNotice
                                ? view->unreadNotices.front().entry.c_str()
                                : view->summary->Text());
  attentionOpen->SetLabel(decision ? B_TRANSLATE("Review decision") : B_TRANSLATE("Open operations"));
  const bool canDismiss = hasNotice && view->unreadNotices.front().severity !=
                                           ProgressView::Severity::Decision;
  Listi::SetViewVisible(attentionDismiss, canDismiss);
  if (canDismiss) {
    auto *message = new BMessage(kDismissError);
    message->AddInt64("notice", view->unreadNotices.front().serial);
    attentionDismiss->SetMessage(message);
  }
}
bool OperationQueue::HasUnreadReceipt(int64 row) const {
  // Called by the report view on its own looper, under the same lock as Record().
  return std::any_of(view->unreadNotices.begin(), view->unreadNotices.end(),
                     [row](const auto &notice) { return notice.row == row; });
}
void OperationQueue::NotifyErrorDismissed(int64 operation, const char *path) {
  BMessage dismissed(kOperationErrorDismissed);
  dismissed.AddInt64("operation", operation);
  dismissed.AddString("path", path);
  Publish(dismissed);
}
bool OperationQueue::Answer(Listi::Decision d, int64 request) {
  {
    std::lock_guard<std::mutex> l(mutex);
    if (cancel || stopping || !awaitingAnswer || request != conflictSerial ||
        answer >= 0 || (askingFat && d != Listi::Decision::Replace && d != Listi::Decision::Abort))
      return false;
    if (d == Listi::Decision::BackupReplace) {
      if (!offerBackup) return false;
    } else if (confirmBackup) {
      if (d != Listi::Decision::Abort) return false;
    } else if (askingFtpName) {
      if (d != Listi::Decision::FtpServerName &&
          d != Listi::Decision::Skip && d != Listi::Decision::Abort)
        return false;
    } else if (int(d) < int(Listi::Decision::Replace) ||
               int(d) > int(allowKeepBoth ? Listi::Decision::KeepBoth : Listi::Decision::Abort))
      return false;
    if (separateOnly && d != Listi::Decision::BackupReplace && d != Listi::Decision::KeepBoth && d != Listi::Decision::Skip &&
        d != Listi::Decision::SkipAll &&
        d != Listi::Decision::Abort)
      return false;
    answer = int(d);
  }
  changed.notify_all();
  return true;
}
bool OperationQueue::Proceed(bigtime_t *waiting) {
  std::unique_lock<std::mutex> l(mutex);
  if (paused) {
    const auto start = system_time();
    changed.wait(l, [this] { return !paused || cancel || stopping; });
    if (waiting) *waiting += system_time() - start;
  }
  return !cancel && !stopping;
}
void OperationQueue::PreviewCopyRule(int64 request, Listi::CopyRule rule) {
  auto state = std::make_shared<Listi::CopyRulePreview>(rule);
  BMessage apply(kApplyCopyRule);
  {
    std::lock_guard<std::mutex> lock(mutex);
    if (!awaitingAnswer || !canPreview || request != conflictSerial || answer >= 0 ||
        cancel || stopping || (rulePreview && !rulePreview->closed)) return;
    apply.AddInt64("request", request);
    apply.AddInt64("preview", ++previewSerial);
    rulePreview = state;
  }
  changed.notify_all();
  Listi::ShowCopyRulePreview(std::move(state), BMessenger(view), apply);
}
bool OperationQueue::ApplyCopyRule(int64 request, int64 preview, bool keepBoth) {
  {
    std::lock_guard<std::mutex> lock(mutex);
    if (!awaitingAnswer || !canPreview || request != conflictSerial || preview != previewSerial ||
        answer >= 0 || cancel || stopping || !rulePreview || !rulePreview->ready ||
        rulePreview->closed || rulePreview->expired || !rulePreview->error.empty() ||
        !rulePreview->matchCount || !rulePreview->Accept(keepBoth))
      return false;
    answer = int(Listi::Decision::ApplyPreview);
  }
  changed.notify_all();
  return true;
}
Listi::Decision OperationQueue::Ask(const std::string &path, const Listi::CopyConflict *copy, const std::string *fatDestination,
                                    bool skipOnly, bool ftpName, const std::string *moveAttribute) {
  int64 request, operation;
  {
    std::lock_guard<std::mutex> l(mutex);
    if (cancel || stopping)
      return Listi::Decision::Abort;
    answer = -1;
    request = ++conflictSerial;
    operation = runningOperation;
    allowKeepBoth = copy != nullptr;
    separateOnly = skipOnly || (copy && copy->separateOnly);
    offerBackup = copy && copy->offerBackup;
    confirmBackup = copy && !copy->verifiedBackup.empty();
    askingFat = fatDestination != nullptr;
    askingFtpName = ftpName;
    awaitingAnswer = true;
    canPreview = copy && copy->preview;
  }
  BMessage m(kConflict);
  m.AddInt64("operation", operation);
  m.AddInt64("request", request);
  m.AddString("path", path.c_str());
  if (ftpName) {
    m.AddBool("ftpName", true);
    m.AddString("detail", "Server name: the server creates a new file. See Details for its actual name.");
  }
  if (fatDestination) {
    m.AddBool("fat", true);
    m.AddString("detail", ("Destination: " + *fatDestination).c_str());
    if (moveAttribute) {
      m.AddBool("fatMove", true);
      m.AddString("detail", ("Attribute not preserved: " + *moveAttribute).c_str());
      m.AddString("detail", "Copy this file without attributes instead of moving it? The original stays in its folder.");
    } else {
      m.AddString("detail", "Copy file contents without Haiku attributes for this job on this FAT volume? Originals stay unchanged.");
    }
  }
  if (skipOnly || (copy && copy->separateOnly))
    m.AddBool("separateOnly", true);
  if (skipOnly) {
    m.AddBool("skipOnly", true);
    m.AddString("detail", "This transfer cannot safely replace the existing file.");
  }
  if (copy && copy->offerBackup) m.AddBool("offerBackup", true);
  if (copy && !copy->verifiedBackup.empty()) {
    m.AddString("verifiedBackup", copy->verifiedBackup.c_str());
    m.AddString("detail", ("Saved revision: " + copy->verifiedBackup).c_str());
    m.AddString("detail", "Abort leaves the existing destination and the backup in place.");
  } else if (copy) {
    if (copy->preview) m.AddBool("copyRulePreview", true);
    m.AddString("detail", ("Incoming: " + DescribeFile(copy->source, copy->sourceSize,
                                                       copy->sourceModified)).c_str());
    const auto target = copy->destinationSize < 0 ? path + " (no longer present)"
        : DescribeFile(path, copy->destinationSize, copy->destinationModified);
    m.AddString("detail", ("Existing: " + target).c_str());
    m.AddString("detail", ("Keep both as: " + copy->proposed).c_str());
  }
  Publish(m);
  std::unique_lock<std::mutex> l(mutex);
  std::shared_ptr<Listi::CopyRulePreview> served;
  for (;;) {
    changed.wait(l, [&] { return answer >= 0 || cancel || stopping || served != rulePreview; });
    if (answer >= 0 || cancel || stopping) break;
    served = rulePreview;
    l.unlock();
    try {
      auto proceed = [&] {
        if (served->closed) return false;
        std::lock_guard<std::mutex> lock(mutex);
        return answer < 0 && !cancel && !stopping;
      };
      copy->preview(proceed, *served);
    } catch (const std::exception &error) {
      served->rows.clear(); // No optimistic matches from an incomplete check.
      served->error = std::string("Incomplete preview: ") + error.what();
    }
    served->ready = true;
    l.lock();
  }
  if (rulePreview) {
    if (answer == int(Listi::Decision::ApplyPreview) && !cancel && !stopping)
      copy->applyPreview(*rulePreview);
    rulePreview->Expire();
  }
  rulePreview.reset();
  canPreview = false;
  awaitingAnswer = false;
  return cancel || stopping ? Listi::Decision::Abort
                            : static_cast<Listi::Decision>(answer);
}
// The worker probes mounts and hashes files without holding the queue or UI lock.
void OperationQueue::CheckDeferred() {
  std::vector<QueuedJob> waiting;
  {
    std::lock_guard<std::mutex> lock(mutex);
    for (const auto &q : jobs)
      if (q.deferred && !q.reconnect.Ready()) waiting.push_back(q);
  }
  for (auto &q : waiting) {
    auto stillWaiting = [&] {
      std::lock_guard<std::mutex> lock(mutex);
      return !stopping && std::any_of(jobs.begin(), jobs.end(),
          [&](const QueuedJob &item) { return item.operation == q.operation; });
    };
    bool armed = false;
    try {
      q.deferred->CheckRegistration();
      if (!q.deferred->Recorded()) {
        q.deferred->RecordSources(stillWaiting);
        armed = true;
      }
      BVolumeRoster roster;
      BVolume volume;
      q.reconnect.destination = Listi::FindReconnectedDestination(
          [&]() -> std::optional<int32_t> {
            if (roster.GetNextVolume(&volume) != B_OK) return std::nullopt;
            return volume.Device();
          },
          [&](int32_t device) { return q.deferred->ReturningFolder(device); }, stillWaiting);
    } catch (const std::exception &error) {
      q.reconnect.error = error.what();
    }
    std::lock_guard<std::mutex> lock(mutex);
    auto live = std::find_if(jobs.begin(), jobs.end(),
        [&](const QueuedJob &item) { return item.operation == q.operation; });
    if (live == jobs.end()) continue; // Cancelled while checking.
    if (q.reconnect.Ready()) {
      if (q.reconnect.destination) {
        BMessage state(kReconnectQueued);
        state.AddInt64("operation", q.operation);
        state.AddString("rateDestination", q.reconnect.destination->folder.c_str());
        events.push_back(state);
      }
      live->reconnect = std::move(q.reconnect);
    } else if (armed) {
      BMessage state(kAwaitReconnect);
      state.AddInt64("operation", q.operation);
      events.push_back(state);
    }
  }
}
void OperationQueue::Loop() {
  Listi::LoadCopyTimings();
  for (;;) {
    QueuedJob queued;
    Listi::DestinationResourceQueue::Lease destination;
    {
      std::unique_lock<std::mutex> l(mutex);
      auto next = jobs.end();
      Listi::DestinationResourceQueue::Instance().WaitForDispatch(l, destination,
          [&](const auto &claim) {
        if (stopping || checkMounts) return true;
        next = Listi::FindRunnableJob(jobs, claim);
        return next != jobs.end();
      });
      if (stopping) return;
      if (checkMounts) {
        checkMounts = false;
        l.unlock();
        CheckDeferred();
        continue;
      }
      queued = std::move(*next);
      jobs.erase(next);
      runningOperation = queued.operation;
      runningDestinationResource = queued.destinationResource;
      if (runningDestinationResource >= 0)
        runningDestination = Listi::DisplayPathBytes(queued.job.destination);
      runningName = std::move(queued.displayName);
      cancel = false;
      paused = false;
    }
    Listi::ArchiveListingScope listingScope;
    if (queued.reconnect.destination) {
      const auto &returning = *queued.reconnect.destination;
      queued.job.destination = queued.job.destinationFolder = returning.folder;
      queued.job.expectedDestination.device = returning.device;
    }
    const auto &job = queued.job;
    const auto *verb = HistoryVerb(job.action, queued.direction);
    const int64 operation = queued.operation;
    // Jobs already waiting when a different job fails must not probe the
    // volume, but jobs with independent endpoints may continue.
    std::string unavailable;
    try {
      if (!queued.reconnect.error.empty()) throw std::runtime_error(queued.reconnect.error);
      RequireAvailableEndpoints(job, true);
    } catch (const std::runtime_error &error) {
      unavailable = error.what();
    }
    const bool ftpDownload = Listi::JobReportStore::IsFtpToLocalCopy(job);
    BString title;
    if (ftpDownload) {
      title = "FTP download";
    } else if (job.action == Listi::Action::CreateArchive) {
      title << verb << ": " << Listi::Leaf(job.destination).c_str();
    } else {
      title << verb << ": ";
      if (job.sources.size() > 1)
        title << int32(job.sources.size()) << B_TRANSLATE(" selected items");
      else
        title << Listi::DisplayPathBytes(Listi::LocationLeaf(job.sources.empty() ? job.destination : job.sources.front())).c_str();
    }
    const bool localCopy = IsOrdinaryLocalCopy(job);
    Listi::CopyRateSampler rate(job.expectedDestination.device);
    BMessage start(kJobUpdate);
    if (localCopy) start.AddString("rateDestination", job.destination.c_str());
    start.AddInt64("operation", operation);
    start.AddString("title", title);
    if (!ftpDownload)
      start.AddString("path", job.sources.empty() ? job.destination.c_str() : job.sources[0].c_str());
    start.AddBool("start", true);
    start.AddBool("singleRename", job.action == Listi::Action::Rename);
    Publish(start);
    uint64_t total = 0;
    if (unavailable.empty() && !job.localHistory &&
        (job.action == Listi::Action::Copy || job.action == Listi::Action::Move ||
         job.action == Listi::Action::Duplicate ||
         job.action == Listi::Action::CreateArchive ||
         job.action == Listi::Action::EditArchive ||
         job.action == Listi::Action::MoveArchive))
      total = EstimateBytes(job.sources, [this] { return Proceed(); });
    BMessage size(kJobUpdate);
    size.AddInt64("operation", operation);
    size.AddInt64("total", total);
    Publish(size);
    std::string activePath;
    uint64_t fileBytes = 0, fileSize = 0;
    uint64_t bytes = 0;
    bigtime_t last = 0;
    Listi::Hooks hooks;
    hooks.captureFileHistory = job.localHistory || job.action == Listi::Action::UndoBulkRename ||
        ((job.action == Listi::Action::Move || job.action == Listi::Action::Rename) &&
         !job.adapterStage && !job.copyForArchiveMove && !Listi::IsVirtual(job.destination) &&
         std::none_of(job.sources.begin(), job.sources.end(), Listi::IsVirtual));
    if (hooks.captureFileHistory && queued.direction == Listi::HistoryDirection::Forward &&
        fileHistory.CanReclaimPin())
      hooks.reclaimFileHistoryBudget = [this] { return fileHistory.ReclaimPin(); };
    hooks.captureReceipt = job.action == Listi::Action::Copy && !Listi::IsVirtual(job.destination);
    hooks.report = NewJobReport(job, hooks.captureReceipt);
    Listi::CopyPlanJournal copyPlan;
    if (localCopy && hooks.captureReceipt) {
      hooks.saveCopyPlan = [&](const auto &revisions) { return copyPlan.Start(job, revisions); };
      hooks.beginPlannedRoot = [&](const auto &source) { copyPlan.Begin(source); };
      hooks.confirmPlannedRoot = [&](const auto &row) { copyPlan.Confirm(row); };
    }
    bigtime_t waiting = 0;
    if (localCopy) {
      hooks.activeCopyClock = [&waiting] { return system_time() - waiting; };
      hooks.beginCopyPayload = [&](int32_t device) {
        rate.BeginFile(device, hooks.activeCopyClock());
      };
      hooks.proceed = [this, &waiting] { return Proceed(&waiting); };
    } else {
      hooks.proceed = [this] { return Proceed(); };
    }
    const auto ask = [&](const std::string &path, const Listi::CopyConflict *copy,
                         const std::string *fat, bool skipOnly) {
      const auto start = system_time();
      const auto decision = Ask(path, copy, fat, skipOnly);
      waiting += system_time() - start;
      return decision;
    };
    if ((job.action == Listi::Action::Copy || job.action == Listi::Action::Move) &&
        !Listi::IsVirtual(job.destination) &&
        std::none_of(job.sources.begin(), job.sources.end(),
                     [](const auto &path) { return Listi::IsVirtual(path); }))
      hooks.copyConflict = [&ask](const auto &c) { return ask(c.destination, &c, nullptr, false); };
    hooks.chooseFtpUploadName = [this](const auto &requested) {
      return Ask(requested, nullptr, nullptr, false, true);
    };
    hooks.confirmFatMoveCopy = [this](const auto &path, const auto &destination, const auto &attribute) {
      return Ask(path, nullptr, &destination, false, false, &attribute) == Listi::Decision::Replace;
    };
    hooks.confirmFatCopy = [&ask](const auto &path, const auto &destination) {
      return ask(path, nullptr, &destination, false) == Listi::Decision::Replace;
    };
    hooks.conflict = [&ask, &job](auto &path) {
      const bool transfer = job.action == Listi::Action::Copy || job.action == Listi::Action::Move;
      return ask(path, nullptr, nullptr, transfer);
    };
    hooks.fileSize = [&](const std::string &path, uint64_t size) {
      activePath = path;
      fileSize = size;
      fileBytes = 0;
    };
    hooks.progress = [&](auto &p, uint64_t n) {
      // For ordinary local Copy, positive progress comes only after complete
      // blocks are written to the staging file (including removable I/O).
      if (localCopy && n) rate.Written(n, hooks.activeCopyClock());
      bytes += n;
      if (p != activePath) {
        activePath = p;
        fileBytes = 0;
        fileSize = 0;
      }
      fileBytes += n;
      if (system_time() - last < 80000)
        return;
      last = system_time();
      BMessage m(kJobUpdate);
      m.AddInt64("operation", operation);
      if (!ftpDownload) m.AddString("path", p.c_str());
      m.AddInt64("bytes", bytes);
      if (localCopy) AddRates(m, rate.History());
      display.SendMessage(&m, (BHandler *)nullptr, 500000);
      BMessage file(kFileProgress);
      file.AddInt64("operation", operation);
      file.AddString("path", p.c_str());
      file.AddInt32("state", 1);
      file.AddFloat("fraction",
                    fileSize
                        ? std::min(0.99f, float(fileBytes) / fileSize)
                        : 0.f);
      main.SendMessage(&file, (BHandler *)nullptr, 500000);
    };
    const bool transfer = job.action == Listi::Action::Copy ||
                          job.action == Listi::Action::Move ||
                          job.action == Listi::Action::MoveArchive ||
                          job.action == Listi::Action::EditArchive;
    std::set<std::string> transferSources;
    if (transfer)
      transferSources.insert(job.sources.begin(), job.sources.end());
    std::pair<std::string, std::string> firstTransfer;
    hooks.fileDone = [&](const std::string &path,
                         const std::string &destination) {
      const bool deliveredRoot = !destination.empty() && transferSources.erase(path) != 0;
      if (deliveredRoot && firstTransfer.first.empty())
        firstTransfer = {path, destination};
      BMessage file(kFileProgress);
      file.AddInt64("operation", operation);
      file.AddString("path", path.c_str());
      file.AddString("destination", destination.c_str());
      file.AddInt32("state", 2);
      file.AddFloat("fraction", 1.f);
      main.SendMessage(&file, (BHandler *)nullptr, 500000);
    };
    std::string failedSource;
    size_t failedFiles = 0;
    hooks.fileFailed = [&](const std::string &path, const std::string &error) {
      BMessage file(kFileProgress);
      file.AddInt64("operation", operation);
      file.AddString("path", path.c_str());
      if (failedSource.empty())
        failedSource = path;
      ++failedFiles;
      const auto line = std::string(verb) + " #" + std::to_string(operation) +
                        " on " + Listi::DisplayPathBytes(Listi::LocationLeaf(path)) + ": " + error;
      file.AddString("error", ftpDownload ? "FTP download failed. See Operations > Details." : line.c_str());
      file.AddInt32("state", 3);
      main.SendMessage(&file, (BHandler *)nullptr, 500000);
    };
    Listi::Result result;
    if (unavailable.empty() && queued.deferred)
      result = Listi::RunDeferredCopy(job, hooks, *queued.deferred);
    else if (unavailable.empty() && queued.retryRevision)
      result = Listi::RunComparedCopy(job, hooks, *queued.retryRevision);
    else if (unavailable.empty())
      result = Listi::Run(job, hooks);
    else {
      result.errors.push_back(unavailable);
      if (job.localHistory)
        for (const auto &row : job.localHistory->rows)
          result.outcomes.push_back({row.source, row.target, "unprocessed", ""});
    }
    if (!result.interruptedCopyFolder.empty())
      Listi::InterruptedVolumes().Block(result.interruptedCopyFolder);
    // Keep the volume until copy I/O, cleanup and interruption registration
    // finish, but do not delay the next owner for report persistence or UI.
    destination.Release();
    if (!result.interruptedCopyFolder.empty()) {
      BMessage unavailable(kVolumeUnavailable);
      be_app_messenger.SendMessage(&unavailable, static_cast<BHandler *>(nullptr), 50000);
    }
    auto &details = *hooks.report;
    if (job.remoteDeletePlan)
      Listi::RemoteDelete::StopBeforeStart(job, [&](const std::string &root, Listi::EntryOutcome row) {
        details.WriteOutcome(row, false, root);
      });
    for (const auto &error : result.errors)
      details.AddError(error);
    for (const auto &row : result.outcomes)
      details.WriteOutcome(row, false);
    if (localCopy && !result.cancelled && !result.skipped && !result.partialCopies &&
        !result.unusableCopyTiming && result.completed == int(job.sources.size()) &&
        !failedFiles && result.errors.empty() && !details.Incomplete() && !details.ErrorCount())
      Listi::RememberCopyTiming(job.expectedDestination.device, result.deliveredCopyBytes, result.activeCopyUsecs);
    const bool renameBatch = job.action == Listi::Action::BulkRename;
    const bool undoBatch = job.action == Listi::Action::UndoBulkRename;
    const auto renameRecovery = renameBatch || undoBatch ? Listi::BulkRenameRecoverySummary(result) : "";
    result.errors.clear();
    result.outcomes.clear();
    const size_t reversible = result.bulkRenameUndo ? result.bulkRenameUndo->sources.size()
                              : result.localHistoryUndo ? result.localHistoryUndo->rows.size() : 0;
    const int delivered = result.completed + result.copiedInsteadOfMoved;
    std::string undoCoverage;
    if (queued.direction == Listi::HistoryDirection::Forward &&
        (job.action == Listi::Action::Rename || job.action == Listi::Action::Move) &&
        size_t(delivered) > reversible) {
      undoCoverage = reversible ? "Undo covers " + std::to_string(reversible) + " of " +
                                  std::to_string(delivered) + " completed entries"
                                : "Undo unavailable for this job";
    }
    // Only this worker accesses history while count is nonzero. Pin handoff
    // can open a file, so finish it before acquiring the UI queue lock.
    fileHistory.Finish(queued.direction, job, result);
    {
      std::lock_guard<std::mutex> l(mutex);
      runningOperation = 0;
      runningDestination.clear();
      runningName.reset();
      --count;
    }
    if (job.archivePasswordToken)
      Listi::DiscardArchiveCreationPassword(job.archivePasswordToken);
    BMessage done(kJobDone);
    if (localCopy) {
      rate.Flush();
      AddRates(done, rate.History());
    }
    done.AddInt64("operation", operation);
    done.AddInt64("tag", job.tag);
    if (result.bulkRenameTargetsRejected)
      done.AddBool("bulkRenameTargetsRejected", true);
    if (job.action == Listi::Action::Move ||
        job.action == Listi::Action::Duplicate ||
        job.action == Listi::Action::CreateArchive ||
        job.action == Listi::Action::EditArchive ||
        job.action == Listi::Action::MoveArchive)
      for (const auto &root : result.completedRoots)
        done.AddString("moved", root.first.c_str());
    const auto progress = renameRecovery.empty()
        ? std::to_string(result.completed) + " completed" : renameRecovery;
    BString summary;
    summary << verb << ": ";
    if (result.copiedInsteadOfMoved) {
      summary << result.completed << B_TRANSLATE(" moved, ") << result.copiedInsteadOfMoved << B_TRANSLATE(" copied instead of moved (")
              << (result.copiedInsteadOfMoved == 1 ? "original retained in place" : "originals retained in place")
              << "), ";
    } else {
      summary << progress.c_str() << ", ";
    }
    summary << result.skipped << B_TRANSLATE(" skipped, ") << int32(details.ErrorCount()) << B_TRANSLATE(" errors");
    if (!result.firstUnconfirmedStage.empty())
      summary << ". Temporary file cleanup unconfirmed; see Details.";
    BString brief(verb);
    if (result.cancelled) brief << B_TRANSLATE(" cancelled");
    brief << ": " << progress.c_str();
    if (result.copiedInsteadOfMoved)
      brief << ", " << result.copiedInsteadOfMoved << B_TRANSLATE(" copied instead (original retained)");
    brief << ", " << result.skipped << B_TRANSLATE(" skipped");
    if (!undoCoverage.empty())
      brief << ". " << undoCoverage.c_str();
    done.AddString("briefResult", brief);
    if (result.partialCopies == 1)
      summary << ". 1 folder partially copied.";
    else if (result.partialCopies > 1)
      summary << ". " << result.partialCopies << B_TRANSLATE(" folders partially copied.");
    if (result.partialDeletions)
      summary << ". " << result.partialDeletions
              << (result.partialDeletions == 1 ? " folder partially deleted." : " folders partially deleted.");
    if (result.unconfirmedDeletions)
      summary << ". Removal unconfirmed for " << result.unconfirmedDeletions << B_TRANSLATE(" entries. See Details.");
    if (result.bulkRenameRecoveryNeeded)
      summary << ". File history cleared. Check entry locations in the operation report.";
    else if (result.cancelled) {
      if (renameBatch || undoBatch)
        summary << ". Cancelled; originals retained.";
      else if (job.action == Listi::Action::Delete)
        summary << ". Cancelled.";
      else
        summary << ". Cancelled; completed entries kept.";
    } else if (renameBatch && result.completed && !reversible)
      summary << ". Undo unavailable: contents could not be verified.";
    if (queued.direction != Listi::HistoryDirection::Forward && result.localHistoryConsumed &&
        !result.completed && !result.bulkRenameRecoveryNeeded)
      summary << ". This history step was retired after rollback. Check Details before another file action.";
    if (!undoCoverage.empty())
      summary << ". " << undoCoverage.c_str() << ".";
    auto sentence = [&](const char *text) {
      summary << (summary.EndsWith(".") ? " " : ". ") << text;
    };
    const char *fat32Issue = "FAT32 compatibility check stopped the copy before writing. "
                             "See Details; reselect files or choose another destination.";
    if (result.fat32PreflightBlocked)
      summary << ". " << fat32Issue;
    if (result.copyLimitations)
      sentence("Metadata or filesystem limitations: see Details. Safely eject removable disks.");
    if (result.recoverableMoves)
      sentence(result.copiedInsteadOfMoved ? "Moved originals kept in source Trash."
                                         : "Cross-volume originals kept in source Trash.");
    if (details.Incomplete())
      sentence("Job report storage unavailable; some details may be missing.");
    done.AddString("result", summary);
    const auto &subject =
        job.sources.empty() ? job.destination : job.sources.front();
    std::string affected = result.bulkRenameRejectedSource;
    if (affected.empty() && failedFiles == 1)
      affected = failedSource;
    // An unattributed batch error is not evidence against the first selected row.
    if (affected.empty() && !((renameBatch || undoBatch) && job.sources.size() > 1 && details.ErrorCount()))
      affected = subject;
    done.AddString("subject", affected.c_str());
    std::string actionLabel = verb;
    if (!affected.empty())
      actionLabel += ": " + Listi::LocationLeaf(affected);
    std::string caption = "#" + std::to_string(operation) + " " + actionLabel;
    const auto sample = details.Page(0, 4);
    if (details.ErrorCount() || details.Incomplete() ||
        result.NeedsRecoveryAttention()) {
      const auto outcome =
          FailureOutcome(job, result, details.ErrorCount(),
                         details.Incomplete(), affected, sample.errors, renameRecovery);
      caption = "#" + std::to_string(operation) + " " + outcome + " · " + actionLabel;
    } else if (result.copiedInsteadOfMoved == 1 && !result.completed)
      caption += " · copied, not moved; original retained";
    else if (result.copiedInsteadOfMoved)
      caption += " · " + std::to_string(result.completed) + " moved, " +
                 std::to_string(result.copiedInsteadOfMoved) +
                 " copied instead; originals retained";
    else if (result.cancelled)
      caption += " · cancelled";
    else if (result.skipped)
      caption += " · " + std::to_string(result.skipped) + " skipped";
    else if (result.copyLimitations)
      caption += " · completed with filesystem limitations";
    else
      caption += " · completed";
    if (!undoCoverage.empty())
      caption += " · " + undoCoverage;
    done.AddString("caption", caption.c_str());
    if (result.copiedInsteadOfMoved || result.skipped || result.copyLimitations)
      done.AddBool("warning", true);
    if (hooks.captureReceipt && !job.sources.empty() &&
        std::all_of(job.sources.begin(), job.sources.end(), [](const auto &p) {
          return !p.empty() && p.front() == '/';
        })) {
      const auto label = std::string(queued.retryRevision ? "Retry copy: " : "Copy: ") +
                         Listi::DisplayPathBytes(Listi::Leaf(job.sources.front()));
      done.AddString("saveCopyTitle", Listi::TimestampedActivity(label).c_str());
    }
    if (result.NeedsRecoveryAttention())
      done.AddBool("seriousResult", true);
    if (!result.interruptedCopyFolder.empty())
      done.AddString("interruptedCopyFolder", result.interruptedCopyFolder.c_str());
    if (transfer && !ftpDownload && !result.fat32PreflightBlocked) {
      const auto &entry = result.completedRoots.empty()
                              ? firstTransfer : result.completedRoots.front();
      if (!entry.first.empty() && !entry.second.empty()) {
        BString transferResult;
        transferResult << Listi::LocationLeaf(entry.first).c_str();
        if (result.completed > 1)
          transferResult << " (+" << result.completed - 1 << ")";
        transferResult << " → " << entry.second.c_str();
        done.AddString("transferResult", transferResult);
        if (job.action == Listi::Action::Copy && !result.cancelled && !result.skipped &&
            !details.ErrorCount() && !details.Incomplete() && !result.copyLimitations) {
          std::string target = Listi::ParentLocation(entry.second);
          std::string compact = "Copied " + (result.completed == 1
              ? Listi::LocationLeaf(entry.first)
              : std::to_string(result.completed) + " items");
          if (result.completed == 1 && Listi::ParseLocation(entry.second).Ftp())
            compact = "Uploaded as " + Listi::LocationLeaf(entry.second);
          else
            compact += " to " + Listi::DisplayPathBytes(Listi::LocationLeaf(target));
          done.AddString("compactResult", compact.c_str());
        }
      }
    }
    if (job.action == Listi::Action::Copy && !job.adapterStage && !job.copyForArchiveMove &&
        !job.sources.empty() && transferSources.empty() &&
        size_t(result.completed) == job.sources.size() && !result.cancelled && !result.skipped &&
        !result.NeedsRecoveryAttention() && !result.copyLimitations && !failedFiles &&
        !details.ErrorCount() && !details.Incomplete()) {
      done.AddBool("confirmedCopy", true);
      if (localCopy && job.expectedDestination.inode >= 0) {
        BMessage destination(kOpenCopyDestination);
        if (destination.AddString("path", job.destination.c_str()) == B_OK &&
            destination.AddInt32("device", job.expectedDestination.device) == B_OK &&
            destination.AddInt64("node", job.expectedDestination.inode) == B_OK)
          done.AddMessage("openDestination", &destination);
      }
    }
    done.AddBool("complete", !result.cancelled && !details.ErrorCount() &&
                                 !details.Incomplete() &&
                                 result.skipped == 0 && !result.copiedInsteadOfMoved);
    done.AddBool("cancelled", result.cancelled);
    if (result.retainedMoveCopy) {
      const auto &[source, destination] = *result.retainedMoveCopy;
      done.AddString("retainedSource", source.c_str());
      done.AddString("retainedDestination", destination.c_str());
    }
    if (details.ErrorCount() || details.Incomplete()) {
      if (details.ErrorCount() == 1 && !details.Incomplete() && failedFiles == 1)
        done.AddString("onlyFailedFile", failedSource.c_str());
      std::string issue = std::string(verb) + " #" + std::to_string(operation);
      if (!result.firstUnconfirmedStage.empty()) {
        issue += ": temporary file may remain: " + result.firstUnconfirmedStage + ". See Details.";
      } else {
        issue += (result.completed || result.partialCopies || result.partialDeletions)
                     ? " partially completed" : " not confirmed";
        if (!ftpDownload && !failedSource.empty())
          issue += ": " + Listi::LocationLeaf(failedSource);
        if (!ftpDownload && !job.destination.empty() && transfer)
          issue += " → " + job.destination;
        const bool historical = details.IsLocalMove() || ftpDownload || details.IsExtraction() || details.IsArchiveCreation();
        issue += historical ? ". See Details for the recorded outcome." : ". Check Details before retrying.";
      }
      done.AddString("issue", result.fat32PreflightBlocked ? fat32Issue : issue.c_str());
    }
    for (const auto &error : sample.errors)
      done.AddString("error", error.c_str());
    if (details.ErrorCount() > sample.errors.size() || details.Incomplete())
      done.AddString("error", "See the job report for available details.");
    done.AddBool("idle", count.load() == 0);
    if (!copyPlan.DirectoryPath().empty()) {
      copyPlan.CloseWriter();
      if (!result.copyPlanUnconfirmed)
        done.AddString("copyPlanDirectory", copyPlan.DirectoryPath().c_str());
    }
    Finish(done, std::move(hooks.report));
  }
}
