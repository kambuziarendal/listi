// SPDX-License-Identifier: MIT
#include "CopyRulePreview.h"
#include "AdaptiveColumnList.h"
#include "ColumnRows.h"
#include <Button.h>
#include <ColumnTypes.h>
#include <LayoutBuilder.h>
#include <MessageRunner.h>
#include <StringView.h>
#include <Window.h>

namespace Listi {
namespace {
constexpr uint32 kRefresh = 'cprf', kApply = 'cpap';
class PreviewWindow : public BWindow {
  std::shared_ptr<CopyRulePreview> state;
  AdaptiveColumnList *rows;
  BStringView *status;
  BButton *close, *apply;
  BMessenger owner;
  BMessage applyRequest;
  bool submitted = false;
  bool displayed = false;
  std::unique_ptr<BMessageRunner> timer;
public:
  PreviewWindow(std::shared_ptr<CopyRulePreview> preview, const BMessenger &target, const BMessage &request)
      : BWindow(BRect(95, 90, 985, 510), preview->rule == CopyRule::DestinationNewer
                  ? "Skip when destination is newer" : "Skip verified identical files",
                B_TITLED_WINDOW, B_AUTO_UPDATE_SIZE_LIMITS), state(std::move(preview)),
        owner(target), applyRequest(request) {
    rows = new AdaptiveColumnList("copy conflict preview rows", B_WILL_DRAW | B_NAVIGABLE, B_FANCY_BORDER);
    rows->SetSortingEnabled(false);
    for (const char *title : {"Source", "Destination", "Rule preview"})
      rows->AddColumn(new BStringColumn(title, 260, 80, 2000, B_TRUNCATE_MIDDLE), rows->CountColumns());
    status = new BStringView("copy conflict preview status", "Checking remaining local conflicts…");
    close = new BButton("cancel conflict preview", "Cancel preview", new BMessage(B_QUIT_REQUESTED));
    apply = new BButton("apply conflict preview", state->rule == CopyRule::DestinationNewer
        ? "Skip newer destinations" : "Skip verified matches", new BMessage(kApply));
    apply->SetEnabled(false);
    BLayoutBuilder::Group<>(this, B_VERTICAL, 6).SetInsets(B_USE_WINDOW_INSETS)
        .Add(rows).Add(status).AddGroup(B_HORIZONTAL).AddGlue().Add(close).Add(apply).End();
    AddShortcut(B_ESCAPE, B_NO_COMMAND_KEY, new BMessage(B_QUIT_REQUESTED));
    BMessage tick(kRefresh);
    timer = std::make_unique<BMessageRunner>(BMessenger(this), &tick, 100000);
  }
  ~PreviewWindow() override { state->Close(); }
  void MessageReceived(BMessage *m) override {
    if (m->what == kApply) {
      if (submitted || !displayed || state->expired || !apply->IsEnabled()) return;
      apply->SetEnabled(false);
      if (owner.SendMessage(&applyRequest) == B_OK) {
        submitted = true;
        status->SetText("Request sent. Each match will be rechecked at its conflict.");
      } else {
        status->SetText("Could not reach the queue. Return to the conflict and reopen the preview.");
      }
      return;
    }
    if (m->what != kRefresh) { BWindow::MessageReceived(m); return; }
    if (state->expired) {
      if (submitted) { PostMessage(B_QUIT_REQUESTED); return; }
      apply->SetEnabled(false);
      ClearColumnRows(*rows);
      status->SetText("This conflict is no longer pending.");
      close->SetLabel("Close");
      timer.reset();
    } else if (state->ready && !displayed) {
      displayed = true;
      apply->SetEnabled(state->error.empty() && state->matchCount > 0);
      for (const auto &pair : state->rows) {
        auto *row = new BRow;
        row->SetField(new BStringField(pair.source.c_str()), 0);
        row->SetField(new BStringField(pair.destination.c_str()), 1);
        row->SetField(new BStringField(pair.result.c_str()), 2);
        rows->AddRow(row);
      }
      status->SetText(state->error.empty()
          ? ("Snapshot: " + std::to_string(state->matchCount)
              + (state->rule == CopyRule::DestinationNewer ? " newer destinations" : " verified identical")
              + ". No decision applied.").c_str()
          : state->error.c_str());
      close->SetLabel("Close");
    }
  }
};
}
void ShowCopyRulePreview(std::shared_ptr<CopyRulePreview> preview, const BMessenger &owner,
                         const BMessage &apply) {
  (new PreviewWindow(std::move(preview), owner, apply))->Show();
}
}
