// SPDX-License-Identifier: MIT
#include "OperationQueue.h"
#include "UnavailableVolume.h"
#include "JobResultsView.h"
#include "ArchivePasswords.h"
#include "ArchiveBackend.h"
#include "VirtualFile.h"
#include "ViewVisibility.h"
#include "WrappedLabel.h"
#include <private/interface/WindowStack.h>
#include <Application.h>
#include <Autolock.h>
#include <Button.h>
#include <CheckBox.h>
#include <MessageRunner.h>
#include <GroupView.h>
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
namespace {
constexpr uint32 kRefreshAttention = 'jatt';
constexpr uint32 kOperationInfo = 'join';
constexpr uint32 kOpenAttention = 'joat';
constexpr uint32 kCancelAll = 'jcab', kJobAccepted = 'jacp',
                 kDismissError = 'jder';

void RequireAvailableEndpoints(const Listi::Job &job, bool resolveLinks = false) {
  const auto requireAvailable = [resolveLinks](const std::string &path) {
    auto &volumes = Listi::InterruptedVolumes();
    if (resolveLinks ? volumes.ContainsResolved(path) : volumes.Contains(path))
      throw std::runtime_error(path + ": " + Listi::kUnavailableVolumeText);
  };
  requireAvailable(job.destination);
  requireAvailable(job.destinationFolder);
  requireAvailable(job.archivePath);
  for (const auto &entry : job.restoreTargets)
    requireAvailable(entry.second.path);
  for (const auto &source : job.sources)
    requireAvailable(source);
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
    return "Create archive";
  case Listi::Action::ExtractArchive:
    return "Extract archive";
  case Listi::Action::EditArchive:
    return "Update archive";
  case Listi::Action::MoveArchive:
    return "Move archive entries";
  case Listi::Action::Copy:
    return "Copy";
  case Listi::Action::ConvertImage:
    return "Convert image";
  case Listi::Action::Move:
    return "Move";
  case Listi::Action::Duplicate:
    return "Duplicate";
  case Listi::Action::Link:
    return "Create link";
  case Listi::Action::Trash:
    return "Move to Trash";
  case Listi::Action::Restore:
    return "Restore";
  case Listi::Action::Delete:
    return "Delete";
  case Listi::Action::MakeFile:
    return "Create file";
  case Listi::Action::Rename:
    return "Rename";
  case Listi::Action::BulkRename:
    return "Bulk rename";
  case Listi::Action::UndoBulkRename:
    return "Undo bulk rename";
  default:
    return "Create directory";
  }
}
// Compact receipts summarize the recorded result; the full paths, errors and
// recovery instructions remain in the selected job's report.
std::string FailureOutcome(const Listi::Job &job, const Listi::Result &result,
                           size_t errors, bool incomplete,
                           const std::string &source,
                           const std::vector<std::string> &reasons) {
  std::string outcome;
  const bool partial = result.completed || result.copiedInsteadOfMoved ||
                       result.NeedsRecoveryAttention();
  if (partial) {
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
  BStatusBar *bar;
  BButton *pause, *cancelButton, *cancelAllButton;
  BGroupView *runControls, *cancelRow;
  enum class Severity { Info, Warning, Error, Decision };
  struct Notice {
    std::string entry;
    Severity severity;
    int64 operation, serial, request, row;
    std::string path;
  };
  std::deque<Notice> unreadNotices;
  std::set<std::pair<int64, std::string>> dismissedErrors;
  bool hasCompletion = false, showCompletedPath = false;
  int64 lastFinished = 0;
  int64 attentionSerial = 0;
  friend class OperationQueue;

  void Record(Severity severity, const std::string &text, int64 operation = 0,
              const std::string &path = "", int64 request = 0, bool show = true,
              const std::string &details = "", const char *caption = nullptr) {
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
                              ++attentionSerial, request, row, path});
  }
  BGroupView *choices, *response;
  BCheckBox *repeat;
  BButton *replaceChoice, *skipChoice, *keepChoice, *abortChoice;
  void AddChoice(BButton *&button, const char *label, Listi::Decision decision) {
    auto message = new BMessage(kAnswer);
    message->AddInt32("decision", int(decision));
    button = new BButton(label, label, message);
    choices->AddChild(button);
  }
  WrappedLabel *comparison[3];
  BView *details;
  BButton *detailsButton;
  bool expanded = false;
  bool choicesVisible = false;
  bool cancelling = false, singleRename = false;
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
    if (!show)
      for (auto line : comparison)
        Listi::SetViewVisible(line, false);
    if (show)
      response->Show();
    else
      response->Hide();
  }
  JobResultsView *results;

public:
  ProgressView(OperationQueue *o)
      : BView("operations", B_WILL_DRAW | B_SUPPORTS_LAYOUT), owner(o) {
    SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
    title = new BStringView("operation", "No queued operations");
    title->SetFont(be_bold_font);
    file = new BStringView("current-file", "");
    file->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));
    file->SetExplicitMinSize(BSize(0, B_SIZE_UNSET));
    file->SetTruncation(B_TRUNCATE_MIDDLE);
    summary = new BStringView("summary", "Ready");
    summary->SetExplicitMinSize(BSize(30, B_SIZE_UNSET));
    summary->SetTruncation(B_TRUNCATE_END);
    title->SetExplicitMinSize(BSize(65, B_SIZE_UNSET));
    title->SetTruncation(B_TRUNCATE_END);
    bar = new BStatusBar("progress");
    bar->SetBarColor(tint_color(ui_color(B_STATUS_BAR_COLOR), 1.2));
    bar->SetBarHeight(4);
    pause = new BButton("pause", "Pause", new BMessage(kPause));
    cancelButton =
        new BButton("cancel-job", "Cancel job", new BMessage(kAbort));
    cancelAllButton =
        new BButton("cancel-all", "Cancel all", new BMessage(kCancelAll));
    pause->SetEnabled(false);
    cancelButton->SetEnabled(false);
    pause->Hide();
    cancelButton->Hide();
    cancelAllButton->SetEnabled(false);
    file->Hide();
    bar->Hide();
    choices = new BGroupView(B_HORIZONTAL, 4);
    AddChoice(keepChoice, "Keep both", Listi::Decision::KeepBoth);
    AddChoice(skipChoice, "Skip", Listi::Decision::Skip);
    AddChoice(replaceChoice, "Replace", Listi::Decision::Replace);
    AddChoice(abortChoice, "Abort", Listi::Decision::Abort);
    repeat = new BCheckBox("repeat-conflict", "Repeat Replace or Skip for remaining conflicts", nullptr);
    response = new BGroupView("pending response", B_VERTICAL, 3);
    response->Hide();
    cancelButton->SetToolTip("Stops this job. Completed work is kept.");
    cancelAllButton->SetToolTip(
        "Stops the current and waiting jobs. Completed work is kept.");
    results = new JobResultsView(owner);
    details = new BGroupView(B_VERTICAL, 5);
    for (auto &line : comparison) {
      line = new WrappedLabel("conflict-detail", "");
      line->Hide();
    }
    BLayoutBuilder::Group<>(response)
        .Add(new BStringView(nullptr, "Needs a response"))
        .Add(comparison[0])
        .Add(comparison[1])
        .Add(comparison[2])
        .Add(choices)
        .Add(repeat);
    cancelRow = new BGroupView(B_HORIZONTAL, 0);
    BLayoutBuilder::Group<>(cancelRow).AddGlue().Add(cancelAllButton);
    cancelRow->Hide();
    BLayoutBuilder::Group<>(details, B_VERTICAL, 5).Add(response).Add(results).Add(cancelRow);
    details->Hide();
    detailsButton = new BButton("Details", new BMessage(kShowJobs));
    runControls = new BGroupView("job controls", B_HORIZONTAL, 6);
    BLayoutBuilder::Group<>(runControls)
        .Add(title)
        .AddGlue()
        .Add(summary)
        .Add(pause)
        .Add(cancelButton)
        .Add(detailsButton);
    BLayoutBuilder::Group<>(this, B_VERTICAL, 4)
        .SetInsets(8, 4, 8, 6)
        .Add(runControls)
        .Add(file)
        .Add(bar)
        .Add(details);
    SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));
  }
  void AttachedToWindow() override {
    pause->SetTarget(this);
    detailsButton->SetTarget(this);
    cancelButton->SetTarget(this);
    cancelAllButton->SetTarget(this);
    for (int32 i = 0; i < choices->CountChildren(); ++i)
      if (auto button = dynamic_cast<BButton *>(choices->ChildAt(i)))
        button->SetTarget(this);
  }
  bool compact = false, visible = true;
  void UpdateVisibility() {
    Listi::SetViewVisible(runControls, activeOperation || !expanded ||
                                           !results->HasActivity());
    Listi::SetViewVisible(detailsButton, !owner->popup);
    if (!activeOperation)
      Listi::SetViewVisible(file, !expanded && showCompletedPath);
    const bool show = !compact || expanded || choicesVisible || activeOperation ||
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
    if ((!show && choicesVisible) || expanded == show) {
      UpdateVisibility();
      return;
    }
    expanded = show;
    if (show)
      details->Show();
    else
      details->Hide();
    detailsButton->SetLabel(show ? "Less" : "Details");
    UpdateVisibility();
  }
  void Toggle() { Expand(!expanded); }
  bool WaitingForDecision() const { return choicesVisible; }
  bool HasActivity() const {
    return owner->Busy() || lastStarted || expanded || !unreadNotices.empty();
  }
  void Dismiss() {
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
    case kShowJobs:
      Toggle();
      break;
    case kFileProgress:
      if (m->GetInt32("state", 0) != 3 || m->GetInt64("operation", 0) <= lastFinished)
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
               m->GetString("caption", nullptr));
      }
      break;
    }
    case kOperationInfo:
      Record(Severity::Info, m->GetString("text", ""), 0, "",
             m->GetInt64("openRequest", 0), true, "",
             m->GetString("caption", nullptr));
      break;
    case kDismissError:
      if (!unreadNotices.empty() &&
          unreadNotices.front().severity != Severity::Decision &&
          m->GetInt64("notice", -1) == unreadNotices.front().serial) {
        const auto operation = unreadNotices.front().operation;
        const auto path = unreadNotices.front().path;
        const bool jobError = unreadNotices.front().severity == Severity::Error;
        unreadNotices.pop_front();
        if (operation && jobError) {
          dismissedErrors.emplace(operation, path);
          if (dismissedErrors.size() > 4096)
            dismissedErrors.erase(dismissedErrors.begin());
          unreadNotices.erase(
              std::remove_if(unreadNotices.begin(), unreadNotices.end(),
                             [&](const auto &error) {
                               return error.operation == operation &&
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
        title->SetText("Failure acknowledged");
        title->SetToolTip("Failure acknowledged");
      }
      break;
    case kPause: {
      const auto operation = m->GetInt64("operation", 0);
      if (operation == activeOperation && owner->Pause(operation))
        pause->SetLabel(!strcmp(pause->Label(), "Pause") ? "Resume" : "Pause");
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
      pause->SetLabel("Pause");
      pause->SetEnabled(false);
      cancelButton->SetEnabled(false);
      if (m->what == kCancelAll)
        cancelAllButton->SetEnabled(false);
      ShowChoices(false);
      summary->SetText("Cancelling. Finishing the current safe step...");
      break;
    }
    case kAnswer: {
      auto decision = static_cast<Listi::Decision>(m->GetInt32("decision", 4));
      if (!repeat->IsHidden() && repeat->Value() == B_CONTROL_ON) {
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
      const bool separate = m->GetBool("separateOnly", false);
      repeat->SetValue(B_CONTROL_OFF);
      repeat->SetLabel(separate ? "Repeat Skip for remaining conflicts"
                                : "Repeat Replace or Skip for remaining conflicts");
      Listi::SetViewVisible(repeat, !singleRename && !fat);
      Listi::SetViewVisible(replaceChoice, !separate);
      Listi::SetViewVisible(keepChoice, !fat && !m->GetBool("skipOnly", false) && m->HasString("detail"));
      Listi::SetViewVisible(skipChoice, !fat);
      replaceChoice->SetLabel(fat ? "Copy without attributes" : "Replace");
      abortChoice->SetLabel(m->GetBool("fatMove", false) ? "Cancel move" : fat ? "Cancel copy" : "Abort");
      for (auto *button : {replaceChoice, skipChoice, keepChoice, abortChoice}) {
        BMessage *answer = new BMessage(*button->Message());
        answer->SetInt64("request", conflictRequest);
        button->SetMessage(answer);
      }
      summary->SetText(fat ? "FAT cannot store Haiku file attributes."
                           : m->GetBool("skipOnly", false) ? "Destination exists. Skip it or abort the job."
                           : separate ? "Destination exists. Choose a separate name or skip."
                           : "Destination exists. Choose how to continue:");
      file->SetText(m->GetString("path", ""));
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
      Expand(true);
      break;
    }
    case kJobAccepted:
      results->Accepted(m->GetInt64("operation", 0), m->GetString("title", ""));
      break;
    case kJobUpdate: {
      const auto operation = m->GetInt64("operation", 0);
      if (m->GetBool("start", false)) {
        if (operation <= lastStarted)
          break;
        lastStarted = activeOperation = operation;
        Listi::SetViewVisible(cancelRow, true);
        singleRename = m->GetBool("singleRename", false);
        results->Started(operation);
        hasCompletion = showCompletedPath = false;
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
        hasByteEstimate = false;
        bar->Reset();
        bar->SetMaxValue(1);
        pause->SetLabel("Pause");
        Listi::SetViewVisible(summary, true);
        summary->SetText("Working. You can keep browsing.");
      }
      if (!activeOperation || operation != activeOperation)
        break;
      if (const char *label = m->GetString("title", nullptr)) {
        title->SetText(label);
        title->SetToolTip(label);
      }
      if (const char *path = m->GetString("path", nullptr)) {
        file->SetText(path);
        file->SetToolTip(path);
      }
      int64 total, bytes;
      if (m->FindInt64("total", &total) == B_OK) {
        hasByteEstimate = total > 0;
        Listi::SetViewVisible(bar, hasByteEstimate);
        bar->SetMaxValue(float(std::max<int64>(1, total)));
      }
      if (m->FindInt64("bytes", &bytes) == B_OK) {
        // Bytes can reach the estimate before publication or source cleanup.
        const float progress = std::min(float(bytes), 0.99f * bar->MaxValue());
        if (hasByteEstimate)
          bar->Update(progress - bar->CurrentValue());
        BString s;
        s << bytes << " bytes processed";
        if (hasByteEstimate)
          bar->SetToolTip(s);
        else
          file->SetToolTip(BString(file->Text()) << "\n" << s);
      }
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
      // A queued cancellation can finish before an older running operation.
      if (operation && operation <= lastStarted && !m->GetBool("beforeStart", false)) {
        if (operation <= lastFinished)
          break;
        lastFinished = operation;
      }
      const bool activeDone = activeOperation && operation == activeOperation;
      if (activeDone) {
        if (m->GetBool("complete", false))
          bar->Update(bar->MaxValue() - bar->CurrentValue());
        summary->SetText(s);
      }
      results->Finished(*m);
      if (activeDone) {
        ShowChoices(false);
        activeOperation = 0;
        pause->SetEnabled(false);
        cancelButton->SetEnabled(false);
        cancelAllButton->SetEnabled(false);
        Listi::SetViewVisible(cancelRow, false);
        Listi::SetViewVisible(pause, false);
        Listi::SetViewVisible(cancelButton, false);
        const char *transfer = m->GetString("transferResult", "");
        hasCompletion = *transfer != '\0';
        if (hasCompletion) {
          file->SetText(transfer);
          file->SetToolTip(transfer);
        }
        showCompletedPath = hasCompletion && !compactResult;
        Listi::SetViewVisible(bar, false);
      }
      if (activeDone && compactResult) {
        title->SetText(compactResult);
        title->SetToolTip(m->GetString("transferResult", compactResult));
        Listi::SetViewVisible(summary, false);
      } else if (!activeOperation && !owner->Busy() && !compactResult) {
        const char *label = !m->HasString("issue") ? "Queue finished" :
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
          *subject)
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
        message->what == kDismissError)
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
  OperationWindow(BWindow *owner, ProgressView *view)
      : BWindow(BRect(0, 0, 775, 285), "Listi operations", B_TITLED_WINDOW,
                B_CLOSE_ON_ESCAPE | B_AUTO_UPDATE_SIZE_LIMITS, owner->Workspaces()),
        view(view) {
    BLayoutBuilder::Group<>(this, B_VERTICAL, 0).Add(view);
    GetLayout()->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNLIMITED));
    CenterIn(owner->Frame());
    MoveOnScreen();
    AddShortcut('W', B_COMMAND_KEY, new BMessage(B_QUIT_REQUESTED));
  }

  void DispatchMessage(BMessage *message, BHandler *target) override {
    // Application shutdown calls QuitRequested directly and must not be
    // vetoed by the behavior of the title-bar close button.
    if (message->what == B_QUIT_REQUESTED && target == this) {
      HidePresentation();
      return;
    }
    BWindow::DispatchMessage(message, target);
  }

  void ShowInBackground() {
    if (!IsHidden() || IsMinimized())
      return;
    const uint32 flags = Flags();
    if (SetFlags(flags | B_AVOID_FRONT | B_AVOID_FOCUS) != B_OK)
      return;
    view->Expand(true);
    Show();
    Sync();
    SetFlags(flags);
  }

  void HidePresentation() {
    // Closing the presentation never cancels work or loses its reports;
    // keep a decision visible until it is explicitly answered.
    if (!view->WaitingForDecision() && !IsHidden())
      Hide();
  }

private:
  ProgressView *view;
};

OperationQueue::OperationQueue(BMessenger m)
    : dock(new OperationsDock(*this)), view(new ProgressView(this)), main(m) {
  dock->GroupLayout()->AddView(view);
  attentionRow = new BGroupView("operation attention", B_HORIZONTAL, 8);
  attentionText = new WrappedLabel("operation attention text", "");
  attentionRow->GroupLayout()->SetInsets(8, 4, 8, 4);
  attentionOpen = new BButton("open operation details", "Open operations",
                              new BMessage(kOpenAttention));
  attentionDismiss =
      new BButton("dismiss action notice", "Dismiss notice", nullptr);
  attentionRow->AddChild(attentionText);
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
  std::deque<QueuedJob> discarded;
  {
    std::lock_guard<std::mutex> l(mutex);
    stopping = true;
    cancel = true;
    paused = false;
    discarded.swap(jobs);
    count -= discarded.size();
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
    RefreshAttention();
    view->SetCompact(false);
    view->results->SetDetached(true);
    popup = new OperationWindow(dock->Window(), view);
    RefreshAttention();
    if (show) {
      view->Expand(true);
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
void OperationQueue::Show() {
  std::optional<BAutolock> lock;
  if (popup && !lock.emplace(popup).IsLocked())
    return;
  view->Expand(true);
  if (popup) {
    if (popup->IsHidden())
      popup->Show();
    popup->Activate();
  }
}
void OperationQueue::Toggle() {
  if (popup)
    Show();
  else
    view->Toggle();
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
bool OperationQueue::CanUndoBulkRename() {
  std::lock_guard<std::mutex> lock(mutex);
  return !count && !stopping && lastBulkRename.has_value();
}
int64 OperationQueue::EnqueueBulkRenameUndo() {
  std::lock_guard<std::mutex> lock(mutex);
  if (count || stopping || !lastBulkRename)
    return 0;
  return EnqueueLocked(*lastBulkRename);
}
int64 OperationQueue::EnqueueLocked(const Listi::Job &j) {
  const int64 operation = ++operationSerial;
  // Publish acceptance under the same lock as insertion so a fast worker or
  // a cancellation can never present the terminal event before the job exists.
  BMessage accepted(kJobAccepted);
  accepted.AddInt64("operation", operation);
  std::string title = Verb(j.action);
  const auto leaf =
      Listi::Leaf(j.sources.empty() ? j.destination : j.sources.front());
  if (!leaf.empty()) {
    title += ": " + leaf;
    if (j.sources.size() > 1)
      title += " (+" + std::to_string(j.sources.size() - 1) + ")";
  }
  accepted.AddString("title", title.c_str());
  events.push_back(accepted);
  jobs.push_back({operation, j});
  count++;
  changed.notify_all();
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
  summary << Verb(queued.job.action) << ": Cancelled before starting.";
  done.AddString("result", summary);
  auto details = std::make_shared<Listi::JobReportStore>();
  for (const auto &path : queued.job.sources)
    details->WriteOutcome({path, "", "unprocessed", ""}, false);
  if (queued.job.sources.empty() && !queued.job.destination.empty())
    details->WriteOutcome({"", queued.job.destination, "unprocessed", ""}, false);
  Finish(done, std::move(details));
}
void OperationQueue::Finish(
    BMessage &done, std::shared_ptr<Listi::JobReportStore> details) {
  details->Seal();
  std::string reportSummary = done.GetString("result", "");
  const char *source, *destination;
  if (done.FindString("retainedSource", &source) == B_OK &&
      done.FindString("retainedDestination", &destination) == B_OK)
    reportSummary += std::string("\nComplete copy retained at: ") + destination +
                     "\nSource left intact: " + source;
  auto report = std::make_shared<JobReport>(
      JobReport{std::move(reportSummary), std::move(details)});
  {
    std::lock_guard<std::mutex> lock(mutex);
    reports.emplace(done.GetInt64("operation", 0), std::move(report));
    while (reports.size() > kFinishedReportLimit)
      reports.erase(reports.begin());
  }
  Publish(done);
}
std::shared_ptr<const OperationQueue::JobReport>
OperationQueue::Report(int64 id) {
  std::lock_guard<std::mutex> lock(mutex);
  auto found = reports.find(id);
  return found == reports.end() ? nullptr : found->second;
}
void OperationQueue::ForgetReports(const std::vector<int64> &presented) {
  std::lock_guard<std::mutex> lock(mutex);
  for (auto id : presented)
    reports.erase(id);
}
void OperationQueue::Publish(const BMessage &done) {
  {
    std::lock_guard<std::mutex> lock(mutex);
    events.push_back(done);
  }
  BMessage wake(kQueueWake);
  main.SendMessage(&wake, (BHandler *)nullptr, 100000);
}
std::vector<BMessage> OperationQueue::TakeEvents() {
  std::lock_guard<std::mutex> lock(mutex);
  std::vector<BMessage> out;
  out.swap(events);
  return out;
}
void OperationQueue::PresentEvent(BMessage &event) {
  // The browser receives all updates. In separate mode the popup looper
  // also needs to be locked before touching its controls or their state.
  std::optional<BAutolock> lock;
  if (popup && !lock.emplace(popup).IsLocked())
    return;
  if (event.what == kOpenAttention) {
    const int64 row = event.GetInt64("row", 0);
    view->results->ShowReceipt(row);
    Show();
    return;
  }
  if (event.what == kRefreshAttention) {
    RefreshAttention();
    return;
  }
  const auto previousStart = view->lastStarted;
  const auto previous = view->attentionSerial;
  view->MessageReceived(&event);
  if (popup && view->lastStarted != previousStart)
    popup->ShowInBackground();
  if (view->attentionSerial != previous || event.what == kDismissError ||
      event.what == kJobDone ||
      (event.what == kJobUpdate && event.GetBool("start", false)))
    RefreshAttention();
  if (popup && view->attentionSerial != previous &&
      !view->unreadNotices.empty()) {
    const auto severity = view->unreadNotices.front().severity;
    if ((severity == ProgressView::Severity::Error ||
         severity == ProgressView::Severity::Decision) &&
        BWindowStack(popup).CountWindows() > 1) {
      view->results->ShowRecent();
      Show();
    }
  }
}

void OperationQueue::RefreshAttention() {
  const bool hasNotice = !view->unreadNotices.empty();
  const bool decision = view->WaitingForDecision();
  Listi::SetViewVisible(attentionRow, hasNotice || decision);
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
  attentionOpen->SetLabel(decision ? "Review decision" : "Open operations");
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
        answer >= 0 || (askingFat && d != Listi::Decision::Replace && d != Listi::Decision::Abort) ||
        int(d) < int(Listi::Decision::Replace) ||
        int(d) > int(allowKeepBoth ? Listi::Decision::KeepBoth : Listi::Decision::Abort))
      return false;
    if (separateOnly && d != Listi::Decision::KeepBoth && d != Listi::Decision::Skip &&
        d != Listi::Decision::SkipAll &&
        d != Listi::Decision::Abort)
      return false;
    answer = int(d);
  }
  changed.notify_all();
  return true;
}
bool OperationQueue::Proceed() {
  std::unique_lock<std::mutex> l(mutex);
  changed.wait(l, [this] { return !paused || cancel || stopping; });
  return !cancel && !stopping;
}
Listi::Decision OperationQueue::Ask(const std::string &path, const Listi::CopyConflict *copy, const std::string *fatDestination,
                                    bool skipOnly, const std::string *moveAttribute) {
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
    askingFat = fatDestination != nullptr;
    awaitingAnswer = true;
  }
  BMessage m(kConflict);
  m.AddInt64("operation", operation);
  m.AddInt64("request", request);
  m.AddString("path", path.c_str());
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
  if (copy) {
    m.AddString("detail", ("Incoming: " + DescribeFile(copy->source, copy->sourceSize,
                                                       copy->sourceModified)).c_str());
    m.AddString("detail", ("Existing: " + DescribeFile(path, copy->destinationSize,
                                                       copy->destinationModified)).c_str());
    m.AddString("detail", ("Keep both as: " + copy->proposed).c_str());
  }
  Publish(m);
  std::unique_lock<std::mutex> l(mutex);
  changed.wait(l, [this] { return answer >= 0 || cancel || stopping; });
  awaitingAnswer = false;
  return cancel || stopping ? Listi::Decision::Abort
                            : static_cast<Listi::Decision>(answer);
}
void OperationQueue::Loop() {
  for (;;) {
    QueuedJob queued;
    {
      std::unique_lock<std::mutex> l(mutex);
      changed.wait(l, [this] { return stopping || !jobs.empty(); });
      if (stopping)
        return;
      queued = std::move(jobs.front());
      jobs.pop_front();
      runningOperation = queued.operation;
      cancel = false;
      paused = false;
    }
    Listi::ArchiveListingScope listingScope;
    const auto &job = queued.job;
    const int64 operation = queued.operation;
    // Jobs already waiting when a different job fails must not probe the
    // volume, but jobs with independent endpoints may continue.
    std::string unavailable;
    try {
      RequireAvailableEndpoints(job, true);
    } catch (const std::runtime_error &error) {
      unavailable = error.what();
    }
    BString title;
    title << Verb(job.action) << ": ";
    if (job.sources.size() > 1)
      title << int32(job.sources.size()) << " selected items";
    else
      title << Listi::LocationLeaf(job.sources.empty() ? job.destination : job.sources.front()).c_str();
    BMessage start(kJobUpdate);
    start.AddInt64("operation", operation);
    start.AddString("title", title);
    start.AddString("path", job.sources.empty() ? job.destination.c_str()
                                                : job.sources[0].c_str());
    start.AddBool("start", true);
    start.AddBool("singleRename", job.action == Listi::Action::Rename);
    Publish(start);
    uint64_t total = 0;
    if (unavailable.empty() &&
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
    hooks.report = std::make_shared<Listi::JobReportStore>();
    hooks.proceed = [this] { return Proceed(); };
    if ((job.action == Listi::Action::Copy || job.action == Listi::Action::Move) &&
        !Listi::IsVirtual(job.destination) &&
        std::none_of(job.sources.begin(), job.sources.end(),
                     [](const auto &path) { return Listi::IsVirtual(path); }))
      hooks.copyConflict = [this](const auto &c) { return Ask(c.destination, &c); };
    hooks.confirmFatCopy = [this](const auto &path, const auto &destination) {
      return Ask(path, nullptr, &destination) == Listi::Decision::Replace;
    };
    hooks.confirmFatMoveCopy = [this](const auto &path, const auto &destination, const auto &attribute) {
      return Ask(path, nullptr, &destination, false, &attribute) == Listi::Decision::Replace;
    };
    hooks.conflict = [this, &job](auto &path) {
      const bool transfer = job.action == Listi::Action::Copy || job.action == Listi::Action::Move;
      return Ask(path, nullptr, nullptr, transfer);
    };
    hooks.fileSize = [&](const std::string &path, uint64_t size) {
      activePath = path;
      fileSize = size;
      fileBytes = 0;
    };
    hooks.progress = [&](auto &p, uint64_t n) {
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
      m.AddString("path", p.c_str());
      m.AddInt64("bytes", bytes);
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
      if (transfer && firstTransfer.first.empty() &&
          transferSources.count(path))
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
      const auto line = std::string(Verb(job.action)) + " #" + std::to_string(operation) +
                        " on " + Listi::LocationLeaf(path) + ": " + error;
      file.AddString("error", line.c_str());
      file.AddInt32("state", 3);
      main.SendMessage(&file, (BHandler *)nullptr, 500000);
    };
    Listi::Result result;
    if (unavailable.empty())
      result = Listi::Run(job, hooks);
    else
      result.errors.push_back(unavailable);
    if (!result.interruptedCopyFolder.empty()) {
      Listi::InterruptedVolumes().Block(result.interruptedCopyFolder);
      BMessage unavailable(kVolumeUnavailable);
      be_app_messenger.SendMessage(&unavailable, static_cast<BHandler *>(nullptr), 50000);
    }
    auto &details = *hooks.report;
    for (const auto &error : result.errors)
      details.AddError(error);
    for (const auto &row : result.outcomes)
      details.WriteOutcome(row, false);
    result.errors.clear();
    result.outcomes.clear();
    const bool renameBatch = job.action == Listi::Action::BulkRename;
    const bool undoBatch = job.action == Listi::Action::UndoBulkRename;
    const bool undoAvailable = result.bulkRenameUndo.has_value();
    {
      std::lock_guard<std::mutex> l(mutex);
      if (renameBatch && result.completed)
        lastBulkRename = std::move(result.bulkRenameUndo);
      if ((undoBatch && result.completed) || result.bulkRenameRecoveryNeeded)
        lastBulkRename.reset();
      result.bulkRenameUndo.reset();
      runningOperation = 0;
      --count;
    }
    if (job.archivePasswordToken)
      Listi::DiscardArchiveCreationPassword(job.archivePasswordToken);
    BMessage done(kJobDone);
    done.AddInt64("operation", operation);
    done.AddInt64("tag", job.tag);
    if (job.action == Listi::Action::Move ||
        job.action == Listi::Action::Duplicate ||
        job.action == Listi::Action::CreateArchive ||
        job.action == Listi::Action::EditArchive ||
        job.action == Listi::Action::MoveArchive)
      for (const auto &root : result.completedRoots)
        done.AddString("moved", root.first.c_str());
    BString summary;
    summary << Verb(job.action) << ": " << result.completed;
    if (result.copiedInsteadOfMoved) {
      summary << " moved, " << result.copiedInsteadOfMoved << " copied instead of moved ("
              << (result.copiedInsteadOfMoved == 1 ? "original retained in place" : "originals retained in place")
              << "), ";
    } else {
      summary << " completed, ";
    }
    summary << result.skipped << " skipped, " << int32(details.ErrorCount()) << " errors";
    if (!result.firstUnconfirmedStage.empty())
      summary << ". Temporary file cleanup unconfirmed; see Details.";
    if (result.partialCopies == 1)
      summary << ". 1 folder partially copied.";
    else if (result.partialCopies > 1)
      summary << ". " << result.partialCopies << " folders partially copied.";
    if (result.partialDeletions)
      summary << ". " << result.partialDeletions
              << (result.partialDeletions == 1 ? " folder partially deleted." : " folders partially deleted.");
    if (result.unconfirmedDeletions)
      summary << ". Removal unconfirmed for " << result.unconfirmedDeletions << " entries. See Details.";
    if (result.bulkRenameRecoveryNeeded)
      summary << ". Check entry locations in the operation report.";
    else if (result.cancelled) {
      if (renameBatch || undoBatch)
        summary << ". Cancelled; originals retained.";
      else if (job.action == Listi::Action::Delete)
        summary << ". Cancelled.";
      else
        summary << ". Cancelled; completed entries kept.";
    } else if (renameBatch && result.completed && !undoAvailable)
      summary << ". Undo unavailable: contents could not be verified.";
    auto sentence = [&](const char *text) {
      summary << (summary.EndsWith(".") ? " " : ". ") << text;
    };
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
    const auto &affected = failedFiles == 1 ? failedSource : subject;
    done.AddString("subject", affected.c_str());
    std::string caption = "#" + std::to_string(operation) + " " +
                          Verb(job.action) + ": " +
                          Listi::LocationLeaf(affected);
    const auto sample = details.Page(0, 4);
    if (details.ErrorCount() || details.Incomplete() ||
        result.NeedsRecoveryAttention()) {
      const auto outcome =
          FailureOutcome(job, result, details.ErrorCount(),
                         details.Incomplete(), affected, sample.errors);
      caption = "#" + std::to_string(operation) + " " + outcome + " · " +
                Verb(job.action) + ": " + Listi::LocationLeaf(affected);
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
    done.AddString("caption", caption.c_str());
    if (result.copiedInsteadOfMoved || result.skipped || result.copyLimitations)
      done.AddBool("warning", true);
    if (result.NeedsRecoveryAttention())
      done.AddBool("seriousResult", true);
    if (!result.interruptedCopyFolder.empty())
      done.AddString("interruptedCopyFolder", result.interruptedCopyFolder.c_str());
    if (transfer) {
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
          done.AddString("compactResult", (compact + " to " + target).c_str());
        }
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
      std::string issue = std::string(Verb(job.action)) + " #" + std::to_string(operation);
      if (!result.firstUnconfirmedStage.empty()) {
        issue += ": temporary file may remain: " + result.firstUnconfirmedStage + ". See Details.";
      } else {
        issue += (result.completed || result.partialCopies || result.partialDeletions)
                     ? " partially completed" : " not confirmed";
        if (!failedSource.empty())
          issue += ": " + Listi::LocationLeaf(failedSource);
        if (!job.destination.empty() && transfer)
          issue += " → " + job.destination;
        issue += ". Check Details before retrying.";
      }
      done.AddString("issue", issue.c_str());
    }
    for (const auto &error : sample.errors)
      done.AddString("error", error.c_str());
    if (details.ErrorCount() > sample.errors.size() || details.Incomplete())
      done.AddString("error", "See the job report for available details.");
    done.AddBool("idle", count.load() == 0);
    Finish(done, std::move(hooks.report));
  }
}
