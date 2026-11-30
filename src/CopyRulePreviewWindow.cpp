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
constexpr uint32 kRefresh = 'cprf';
class PreviewWindow : public BWindow {
  std::shared_ptr<CopyRulePreview> state;
  AdaptiveColumnList *rows;
  BStringView *status;
  BButton *close;
  bool displayed = false;
  std::unique_ptr<BMessageRunner> timer;
public:
  explicit PreviewWindow(std::shared_ptr<CopyRulePreview> preview)
      : BWindow(BRect(95, 90, 985, 510), "Skip verified identical files",
                B_TITLED_WINDOW, B_AUTO_UPDATE_SIZE_LIMITS), state(std::move(preview)) {
    rows = new AdaptiveColumnList("copy conflict preview rows", B_WILL_DRAW | B_NAVIGABLE, B_FANCY_BORDER);
    rows->SetSortingEnabled(false);
    for (const char *title : {"Source", "Destination", "Rule preview"})
      rows->AddColumn(new BStringColumn(title, 260, 80, 2000, B_TRUNCATE_MIDDLE), rows->CountColumns());
    status = new BStringView("copy conflict preview status", "Checking remaining local conflicts…");
    close = new BButton("cancel conflict preview", "Cancel preview", new BMessage(B_QUIT_REQUESTED));
    BLayoutBuilder::Group<>(this, B_VERTICAL, 6).SetInsets(B_USE_WINDOW_INSETS)
        .Add(rows).Add(status).AddGroup(B_HORIZONTAL).AddGlue().Add(close).End();
    AddShortcut(B_ESCAPE, B_NO_COMMAND_KEY, new BMessage(B_QUIT_REQUESTED));
    BMessage tick(kRefresh);
    timer = std::make_unique<BMessageRunner>(BMessenger(this), &tick, 100000);
  }
  ~PreviewWindow() override { state->closed = true; }
  void MessageReceived(BMessage *m) override {
    if (m->what != kRefresh) { BWindow::MessageReceived(m); return; }
    if (state->expired) {
      ClearColumnRows(*rows);
      status->SetText("This conflict is no longer pending.");
      close->SetLabel("Close");
      timer.reset();
    } else if (state->ready && !displayed) {
      displayed = true;
      size_t matches = 0;
      for (const auto &pair : state->rows) {
        auto *row = new BRow;
        row->SetField(new BStringField(pair.source.c_str()), 0);
        row->SetField(new BStringField(pair.destination.c_str()), 1);
        row->SetField(new BStringField(pair.result.c_str()), 2);
        rows->AddRow(row);
        matches += pair.result == "Verified identical";
      }
      status->SetText(state->error.empty()
          ? ("Snapshot: " + std::to_string(matches) + " verified identical. No decision applied.").c_str()
          : state->error.c_str());
      close->SetLabel("Close");
    }
  }
};
}
void ShowCopyRulePreview(std::shared_ptr<CopyRulePreview> preview) {
  (new PreviewWindow(std::move(preview)))->Show();
}
}
