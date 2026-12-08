// SPDX-License-Identifier: MIT
#include "CopyCheckWindow.h"
#include "CopyCheck.h"
#include "AdaptiveScrollView.h"
#include "DisplayPathBytes.h"
#include "ReadWorker.h"
#include "WrappedLabel.h"
#include <Button.h>
#include <LayoutBuilder.h>
#include <Messenger.h>
#include <Window.h>
#include <memory>
#include <stdexcept>
#include <utility>

namespace Listi {
namespace {
constexpr uint32 kInspect = 'cins', kReport = 'cire', kToggle = 'citg';
class Reader : public ReadWorker {
  Job job;
  BMessenger window;
  std::shared_ptr<std::atomic_bool> cancelled;
public:
  Reader(Job job, BMessenger window, std::shared_ptr<std::atomic_bool> cancelled)
      : ReadWorker("Copy check reader"), job(std::move(job)), window(window), cancelled(cancelled) {}
  void MessageReceived(BMessage *message) override {
    if (message->what != kInspect) { ReadWorker::MessageReceived(message); return; }
    BMessage done(kReport);
    try {
      const auto report = CheckLocalCopy(job, [&] {
        if (cancelled->load()) throw std::runtime_error("Check cancelled.");
      });
      done.AddString("summary", report.summary.c_str());
      done.AddString("scope", report.scope.c_str());
      done.AddString("details", report.details.c_str());
    } catch (const std::exception &e) {
      done.AddString("scope", e.what());
    }
    if (!cancelled->load()) window.SendMessage(&done, static_cast<BHandler *>(nullptr), 50000);
  }
};
class CheckWindow : public BWindow {
  ReadWorker *reader;
  std::shared_ptr<std::atomic_bool> cancelled = std::make_shared<std::atomic_bool>(false);
  WrappedLabel *summary, *scope;
  BButton *toggle;
  ThemeTextView *detail;
  BScrollView *scroll;
public:
  CheckWindow(BWindow *owner, Job job)
      : BWindow(BRect(0, 0, 480, 180), "Check before copying", B_TITLED_WINDOW_LOOK,
          B_MODAL_SUBSET_WINDOW_FEEL, B_AUTO_UPDATE_SIZE_LIMITS | B_CLOSE_ON_ESCAPE) {
    summary = new WrappedLabel("copy check summary", "Checking selected entries…");
    scope = new WrappedLabel("copy check scope", "");
    detail = new ThemeTextView("copy check details", B_DOCUMENT_BACKGROUND_COLOR, B_DOCUMENT_TEXT_COLOR);
    detail->MakeEditable(false);
    detail->SetWordWrap(true);
    scroll = new AdaptiveScrollView("copy check findings", detail, false);
    scroll->SetExplicitMinSize(BSize(240, 100));
    scroll->Hide();
    toggle = new BButton("copy check toggle", "Show details", new BMessage(kToggle));
    toggle->Hide();
    const auto target = "To: " + DisplayPathBytes(job.destination);
    BLayoutBuilder::Group<>(this, B_VERTICAL, 6).SetInsets(10)
        .Add(new WrappedLabel("copy check destination", target.c_str()))
        .Add(summary).Add(scope).Add(scroll)
        .AddGroup(B_HORIZONTAL, 6).Add(toggle).AddGlue()
        .Add(new BButton("Close", new BMessage(B_QUIT_REQUESTED))).End();
    AddToSubset(owner);
    CenterIn(owner->Frame());
    MoveOnScreen();
    reader = new Reader(std::move(job), BMessenger(this), cancelled);
    if (!StartReadWorker(reader) || reader->PostMessage(kInspect) != B_OK)
      summary->SetMessage("Check unavailable. Nothing was checked.");
  }
  ~CheckWindow() override {
    cancelled->store(true);
    RetireReadWorker(reader);
  }
  void MessageReceived(BMessage *m) override {
    if (m->what == kReport) {
      summary->SetMessage(m->GetString("summary", "Check incomplete."));
      scope->SetMessage(m->GetString("scope", ""));
      const char *text = m->GetString("details", "");
      detail->SetText(text);
      if (*text) toggle->Show();
    } else if (m->what == kToggle) {
      const bool show = scroll->IsHidden(scroll);
      if (show) scroll->Show(); else scroll->Hide();
      toggle->SetLabel(show ? "Hide details" : "Show details");
    } else BWindow::MessageReceived(m);
  }
};
}
void ShowCopyCheck(BWindow *owner, Job job) {
  (new CheckWindow(owner, std::move(job)))->Show();
}
}
