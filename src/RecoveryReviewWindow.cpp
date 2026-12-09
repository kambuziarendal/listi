// SPDX-License-Identifier: MIT
#include "RecoveryReviewWindow.h"
#include "AdaptiveScrollView.h"
#include "DestinationResourceQueue.h"
#include "FileOperation.h"
#include "RecoveryInventory.h"
#include "ReadWorker.h"
#include "ReadStatus.h"
#include "ThemeTextView.h"
#include "WindowOverview.h"
#include "DisplayPathBytes.h"
#include "VirtualFile.h"
#include <Alert.h>
#include <Button.h>
#include <Invoker.h>
#include <LayoutBuilder.h>
#include <Messenger.h>
#include <StringView.h>
#include <Window.h>
#include <exception>
#include <Catalog.h>

#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "RecoveryReviewWindow"


namespace Listi {
namespace {
constexpr uint32 kCheckPaths = 'rcch';
constexpr uint32 kReviewPartial = 'rcvp', kConfirmPartial = 'rccp';
// A stuck identity probe must not exhaust the slots for reading journals.
std::atomic<unsigned> journalReaders{0}, identityReaders{0}, resumeReaders{0};
struct ReviewRead {
  std::atomic<bool> closed{false}, done{false}, started{false};
  std::string text, error;
  std::optional<PartialCopyReview> partial;
  bool resuming = false;

  void Cancel() {
    closed.store(true);
    if (resuming) DestinationResourceQueue::Instance().WakeDispatch();
  }
};

class JournalWorker : public ReadWorker {
  std::string folder;
  std::shared_ptr<ReviewRead> read;
  RecoveryReview mode;
  std::atomic<unsigned> &readers;
public:
  JournalWorker(const std::string &folder, const std::shared_ptr<ReviewRead> &read,
                RecoveryReview mode, std::atomic<unsigned> &readers)
      : ReadWorker("Recovery inventory reader"), folder(folder), read(read), mode(mode),
        readers(readers) {}
  ~JournalWorker() override { --readers; }
  void MessageReceived(BMessage *message) override {
    if (message->what != kCheckPaths) {
      ReadWorker::MessageReceived(message);
      return;
    }
    try {
      if (read->resuming) {
        Hooks hooks;
        hooks.proceed = [&] { return !read->closed.load(); };
        DestinationResourceQueue::Lease destination;
        const bool acquired = DestinationResourceQueue::Instance().WaitForDestination(
            read->partial->parentIdentity.st_dev, destination, read->closed);
        if (!acquired || read->closed.load()) {
          read->text = "Resume cancelled before starting. Check local paths to review the saved part again.";
          read->done.store(true);
          return;
        }
        read->started.store(true);
        const auto result = RunPartialCopy(*read->partial, hooks);
        destination.Release();
        if (result.completed == 1 && result.errors.empty() && !result.cancelled) {
          read->text = "Resumed copy delivered: " + DisplayPathBytes(read->partial->destination);
          if (!result.outcomes.empty()) read->text += "\n" + result.outcomes.front().detail;
        } else {
          read->text = result.cancelled ? "Resume cancelled." : "Resume did not confirm delivery.";
          for (const auto &error : result.errors) read->text += "\n" + error;
          read->text += "\nCheck local paths again before retrying. If publication was already attempted, inspect both names.";
        }
      } else {
        read->text = ReviewRecovery(folder, mode, &read->closed, &read->partial);
      }
    } catch (const std::exception &error) {
      read->error = error.what();
    }
    read->done.store(true);
  }
};

class ReviewWindow : public WorkingWindow {
  std::string inventory;
  std::shared_ptr<ReviewRead> pending;
  Listi::ReadWorker *worker = nullptr;
  ThemeTextView *report;
  BStringView *status;
  BButton *check, *resume;
  std::optional<PartialCopyReview> reviewed;
  bool hasJournal = false, confirming = false;
  int64 resumeOperation = 0;

  void PublishResume(LiveJobState state) {
    const auto &destination = pending->partial->destination;
    SetLiveVolumeJobs({{resumeOperation, "Resume copy: " + DisplayPathBytes(LocationLeaf(destination)),
                       DisplayPathBytes(destination), state}});
  }

  void Collect() {
    if (!pending) return;
    if (!pending->done.load()) {
      if (pending->started.exchange(false) && !pending->closed.load()) {
        status->SetText(B_TRANSLATE("Verifying and resuming…"));
        PublishResume(LiveJobState::Running);
      }
      return;
    }
    if (pending->error.empty()) {
      report->SetText(pending->text.c_str());
      hasJournal = true;
      if (!pending->resuming) reviewed = std::move(pending->partial);
    }
    status->SetText(pending->error.c_str());
    if (pending->resuming) SetLiveVolumeJobs({});
    RetireReadWorker(worker);
    pending.reset();
    check->SetLabel(hasJournal ? B_TRANSLATE("Check local paths") : B_TRANSLATE("Retry journal"));
    check->SetEnabled(true);
    resume->SetEnabled(reviewed.has_value());
    SetPulseRate(0);
  }

  void Load(std::optional<PartialCopyReview> confirmed = {}) {
    if (pending || confirming)
      return;
    const bool resuming = confirmed.has_value();
    auto mode = hasJournal ? RecoveryReview::CheckLocalPaths : RecoveryReview::JournalOnly;
    auto &readers = resuming ? resumeReaders : hasJournal ? identityReaders : journalReaders;
    if (readers.fetch_add(1) >= (resuming ? 1u : 2u)) {
      --readers;
      status->SetText(B_TRANSLATE("Other recovery reads are still pending. Try again later."));
      return;
    }
    try {
      pending = std::make_shared<ReviewRead>();
      pending->partial = std::move(confirmed);
      pending->resuming = resuming;
      worker = new JournalWorker(inventory, pending, mode, readers);
    } catch (const std::exception &error) {
      --readers;
      pending.reset();
      status->SetText(error.what());
      return;
    }
    // StartReadWorker takes ownership even if all registered slots are full.
    BMessage begin(kCheckPaths);
    if (!StartReadWorker(worker) ||
        BMessenger(worker).SendMessage(&begin, static_cast<BHandler *>(nullptr), 0) != B_OK) {
      RetireReadWorker(worker);
      pending.reset();
      status->SetText(B_TRANSLATE("Cannot start a recovery reader. Try again later."));
      return;
    }
    reviewed.reset();
    resume->SetEnabled(false);
    check->SetEnabled(resuming);
    if (resuming) {
      ++resumeOperation;
      check->SetLabel(B_TRANSLATE("Cancel resume"));
      PublishResume(LiveJobState::Queued);
    }
    status->SetText(resuming ? B_TRANSLATE("Waiting for destination volume…") :
        hasJournal ? B_TRANSLATE("Checking local paths…") : B_TRANSLATE("Reading recovery journal…"));
    SetPulseRate(100000);
  }

  void Confirm() {
    if (!reviewed || pending || confirming) return;
    confirming = true;
    check->SetEnabled(false);
    resume->SetEnabled(false);
    const auto &copy = *reviewed;
    auto description = "Source: " + DisplayPathBytes(copy.source) +
        "\nDestination: " + DisplayPathBytes(copy.destination) +
        "\nPrivate part: " + DisplayPathBytes(copy.stage) + "\n\nListi will verify " +
        std::to_string(copy.stageIdentity.st_size) + " existing bytes, then copy the missing " +
        std::to_string(copy.space.stageGrowth) +
        " source bytes. The destination must remain unused.\n\n" + copy.space.Requirement(" remaining bytes") +
        copy.space.ReportedFree();
    if (copy.space.state == BfsCopySpaceState::Unknown)
      description += " Available space could not be checked.";
    else if (copy.space.state == BfsCopySpaceState::Insufficient)
      description += copy.space.ShortfallNotice();
    description += " This estimate does not reserve space. Listi checks again before writing.";
    auto *alert = new BAlert("Resume one partial copy", description.c_str(),
                            B_TRANSLATE("Cancel"), B_TRANSLATE("Verify and resume"), nullptr, B_WIDTH_AS_USUAL, B_WARNING_ALERT);
    alert->SetShortcut(0, B_ESCAPE);
    alert->Go(new BInvoker(new BMessage(kConfirmPartial), BMessenger(this)));
  }
public:
  explicit ReviewWindow(const std::string &folder)
      : WorkingWindow(BRect(0, 0, 610, 365), "Listi recovery review", "Recovery review",
                      B_CLOSE_ON_ESCAPE | B_AUTO_UPDATE_SIZE_LIMITS), inventory(folder) {
    report = new ThemeTextView("recovery records", B_DOCUMENT_BACKGROUND_COLOR,
                               B_DOCUMENT_TEXT_COLOR);
    report->MakeEditable(false);
    report->MakeSelectable(true);
    report->SetWordWrap(true);
    auto *scroll = new AdaptiveScrollView("recovery scroll", report, false);
    scroll->SetExplicitMinSize(BSize(320, 140));
    status = new ReadStatus("recovery status", "", [this] { Collect(); });
    check = new BButton("check paths", B_TRANSLATE("Retry journal"), new BMessage(kCheckPaths));
    resume = new BButton("review partial", B_TRANSLATE("Review partial copy…"), new BMessage(kReviewPartial));
    resume->SetEnabled(false);
    BLayoutBuilder::Group<>(this, B_VERTICAL).SetInsets(8)
        .Add(scroll)
        .AddGroup(B_HORIZONTAL).Add(status).AddGlue().Add(resume).Add(check).End();
    Load();
  }
  ~ReviewWindow() override {
    if (pending)
      pending->Cancel();
    RetireReadWorker(worker);
  }
  void MessageReceived(BMessage *message) override {
    if (message->what == kCheckPaths) {
      if (pending && pending->resuming) {
        pending->Cancel();
        PublishResume(LiveJobState::Cancelling);
        check->SetEnabled(false);
        status->SetText(B_TRANSLATE("Cancelling resume…"));
      } else Load();
    } else if (message->what == kReviewPartial) {
      Confirm();
    } else if (message->what == kConfirmPartial && confirming && !message->IsSourceRemote()) {
      confirming = false;
      check->SetEnabled(true);
      resume->SetEnabled(reviewed.has_value());
      if (message->GetInt32("which", 0) == 1) Load(reviewed);
    } else if (message->what == kAttendLiveJob) {
      if (!message->IsSourceRemote() && message->GetInt64("owner", 0) == WindowId() &&
          message->GetInt64("operation", 0) == resumeOperation &&
          pending && pending->resuming && !pending->done.load())
        RaiseWindow();
    } else
      WorkingWindow::MessageReceived(message);
  }
};
}
BWindow *OpenRecoveryReview(BRect owner, const std::string &inventory) {
  auto *window = new ReviewWindow(inventory);
  window->CenterIn(owner);
  window->Show();
  return window;
}
}
