// SPDX-License-Identifier: MIT
#include "CopyRulePreview.h"
#include "AdaptiveColumnList.h"
#include "ColumnRows.h"
#include "DisplayPathBytes.h"
#include "Utf8Prefix.h"
#include <Button.h>
#include <ColumnTypes.h>
#include <LayoutBuilder.h>
#include <MessageRunner.h>
#include <StringView.h>
#include <Window.h>
#include <Catalog.h>

#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "CopyRulePreviewWindow"


namespace Listi {
namespace {
constexpr uint32 kRefresh = 'cprf', kApply = 'cpap', kKeep = 'cpkb';
std::string DescribeOmission(const CopyRulePreview::NotTested &entries, const char *reason) {
  auto label = std::to_string(entries.count) + " " + reason;
  if (!entries.count) return label;
  const auto name = Leaf(entries.firstPath);
  const auto keep = Utf8PrefixBytes(name, 28);
  return label + " (e.g. " + DisplayPathBytes(name.substr(0, keep), PathByteDisplay::QuotedLiteral)
      + (keep < name.size() ? "…" : "") + ")";
}

class PreviewWindow : public BWindow {
  std::shared_ptr<CopyRulePreview> state;
  AdaptiveColumnList *rows;
  BStringView *status, *scope;
  BButton *close, *apply, *keep;
  BMessenger owner;
  BMessage applyRequest;
  bool submitted = false;
  bool displayed = false;
  std::unique_ptr<BMessageRunner> timer;
public:
  PreviewWindow(std::shared_ptr<CopyRulePreview> preview, const BMessenger &target, const BMessage &request)
      : BWindow(BRect(95, 90, 985, 510), LabelsFor(preview->rule).title,
                B_TITLED_WINDOW, B_AUTO_UPDATE_SIZE_LIMITS), state(std::move(preview)),
        owner(target), applyRequest(request) {
    rows = new AdaptiveColumnList("copy conflict preview rows", B_WILL_DRAW | B_NAVIGABLE, B_FANCY_BORDER);
    rows->SetSortingEnabled(false);
    const bool sizes = IsSizeRule(state->rule);
    for (const char *title : {"Source", "Destination", "Rule preview"})
      rows->AddColumn(new BStringColumn(title, sizes ? 185 : 260, 80, 2000, B_TRUNCATE_MIDDLE), rows->CountColumns());
    if (sizes) {
      for (const char *title : {"Source bytes", "Destination bytes"})
        rows->AddColumn(new BStringColumn(title, 114, 85, 350, B_TRUNCATE_END), rows->CountColumns());
      rows->AddColumn(new BStringColumn("Dest. minus source (bytes)", 166, 85, 350, B_TRUNCATE_END), rows->CountColumns());
    }
    status = new BStringView("copy conflict preview status", B_TRANSLATE("Checking remaining local conflicts…"));
    scope = new BStringView("copy rule scope", "");
    scope->Hide();
    close = new BButton("cancel conflict preview", B_TRANSLATE("Cancel preview"), new BMessage(B_QUIT_REQUESTED));
    apply = new BButton("apply conflict preview", LabelsFor(state->rule).apply, new BMessage(kApply));
    keep = new BButton("keep both conflict preview", B_TRANSLATE("Keep both for matches"), new BMessage(kKeep));
    keep->SetEnabled(false);
    if (state->rule == CopyRule::Identical) keep->Hide();
    apply->SetEnabled(false);
    BLayoutBuilder::Group<>(this, B_VERTICAL, 6).SetInsets(B_USE_WINDOW_INSETS)
        .Add(rows).Add(scope).Add(status).AddGroup(B_HORIZONTAL).AddGlue().Add(close).Add(keep).Add(apply).End();
    GetLayout()->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNLIMITED));
    AddShortcut(B_ESCAPE, B_NO_COMMAND_KEY, new BMessage(B_QUIT_REQUESTED));
    BMessage tick(kRefresh);
    timer = std::make_unique<BMessageRunner>(BMessenger(this), &tick, 100000);
  }
  ~PreviewWindow() override { state->Close(); }
  void MessageReceived(BMessage *m) override {
    if (m->what == kApply || m->what == kKeep) {
      if (submitted || !displayed || state->expired || !apply->IsEnabled()) return;
      const bool keepBoth = m->what == kKeep;
      if (keepBoth && !keep->IsEnabled()) return;
      keep->SetEnabled(false);
      apply->SetEnabled(false);
      applyRequest.SetBool("keepBoth", keepBoth);
      if (owner.SendMessage(&applyRequest) == B_OK) {
        submitted = true;
        status->SetText(B_TRANSLATE("Request sent. Each match will be rechecked at its conflict."));
      } else {
        status->SetText(B_TRANSLATE("Could not reach the queue. Return to the conflict and reopen the preview."));
      }
      return;
    }
    if (m->what != kRefresh) { BWindow::MessageReceived(m); return; }
    if (state->expired) {
      if (submitted) { PostMessage(B_QUIT_REQUESTED); return; }
      apply->SetEnabled(false);
      keep->SetEnabled(false);
      if (!scope->IsHidden(scope)) scope->Hide();
      ClearColumnRows(*rows);
      status->SetText(B_TRANSLATE("This conflict is no longer pending."));
      close->SetLabel(B_TRANSLATE("Close"));
      timer.reset();
    } else if (state->ready && !displayed) {
      displayed = true;
      apply->SetEnabled(state->error.empty() && state->matchCount > 0);
      keep->SetEnabled(apply->IsEnabled() && state->rule != CopyRule::Identical);
      for (const auto &pair : state->rows) {
        auto *row = new BRow;
        row->SetField(new BStringField(pair.source.c_str()), 0);
        row->SetField(new BStringField(pair.destination.c_str()), 1);
        row->SetField(new BStringField(pair.result.c_str()), 2);
        if (IsSizeRule(state->rule)) {
          auto bytes = [](off_t size) { return size >= 0 ? std::to_string(size) : std::string("Unknown"); };
          row->SetField(new BStringField(bytes(pair.sourceBytes).c_str()), 3);
          row->SetField(new BStringField(bytes(pair.destinationBytes).c_str()), 4);
          std::string difference = "Unknown";
          if (pair.sourceBytes >= 0 && pair.destinationBytes >= 0) {
            const auto delta = pair.destinationBytes - pair.sourceBytes;
            difference = (delta > 0 ? "+" : "") + std::to_string(delta);
          }
          row->SetField(new BStringField(difference.c_str()), 5);
        }
        rows->AddRow(row);
      }
      if (state->error.empty() && (state->noDestination.count || state->notPending.count)) {
        std::string detail = "Visited entries not tested: " + DescribeOmission(state->noDestination, "without a destination")
            + ", " + DescribeOmission(state->notPending, "no longer pending") + ".";
        scope->SetText(detail.c_str());
        scope->Show();
      }
      status->SetText(state->error.empty()
          ? ("Snapshot: " + std::to_string(state->matchCount)
              + " " + LabelsFor(state->rule).summary
              + ". No decision applied.").c_str()
          : state->error.c_str());
      close->SetLabel(B_TRANSLATE("Close"));
    }
  }
};
}
void ShowCopyRulePreview(std::shared_ptr<CopyRulePreview> preview, const BMessenger &owner,
                         const BMessage &apply) {
  (new PreviewWindow(std::move(preview), owner, apply))->Show();
}
}
