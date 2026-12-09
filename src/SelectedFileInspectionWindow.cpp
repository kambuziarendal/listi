// SPDX-License-Identifier: MIT
#include "SelectedFileInspectionWindow.h"
#include "AdaptiveScrollView.h"
#include "DisplayPathBytes.h"
#include "Pane.h"
#include "ReadWorker.h"
#include "ThemeTextView.h"
#include "WindowOverview.h"
#include <Button.h>
#include <LayoutBuilder.h>
#include <Catalog.h>

#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "SelectedFileInspectionWindow"


namespace Listi {
std::optional<SelectedInspectionPair> SelectedPairForInspection(const Pane &pane) {
  if (pane.SelectionRevision() < 0 || pane.IsSearchList() || pane.Path()[0] != '/' ||
      pane.LastSelectionSummary().selected != 2)
    return std::nullopt;
  return pane.ExportModel().SelectedFilePair(pane.DisplayedRows());
}

namespace {
constexpr uint32 kText = 'sfpt', kBytes = 'sfpb', kDone = 'sfpd';

class PairReadWorker : public ReadWorker {
  const SelectedInspectionPair pair;
  const BMessenger target;
  const std::shared_ptr<std::atomic<bool>> cancelled;
public:
  PairReadWorker(SelectedInspectionPair selection, BMessenger destination,
                 std::shared_ptr<std::atomic<bool>> cancel)
      : ReadWorker("file pair inspection"), pair(std::move(selection)), target(destination),
        cancelled(std::move(cancel)) {}

  void MessageReceived(BMessage *message) override {
    if (message->what != kText && message->what != kBytes)
      return ReadWorker::MessageReceived(message);
    TransferControl control;
    control.proceed = [this] { return !cancelled->load(); };
    const auto mode = message->what == kText ? CompareInspection::Text : CompareInspection::Bytes;
    const auto result = InspectSelectedPair(pair, mode, control);
    BMessage done(kDone);
    done.AddString("result", result.c_str());
    target.SendMessage(&done);
  }
};

class FilePairWindow : public WorkingWindow {
  ReadWorker *reader = nullptr;
  const std::shared_ptr<std::atomic<bool>> cancelled = std::make_shared<std::atomic<bool>>(false);
  std::string labels;
  ThemeTextView *output;
  BButton *text, *bytes;
  bool reading = false;
public:
  explicit FilePairWindow(SelectedInspectionPair pair)
      : WorkingWindow(BRect(120, 100, 850, 470), "Listi: Inspect selected files",
                      "File pair inspection", B_AUTO_UPDATE_SIZE_LIMITS),
        labels("Left file: " + DisplayPathBytes(pair[0].path, PathByteDisplay::QuotedLiteral) +
               "\nRight file: " + DisplayPathBytes(pair[1].path, PathByteDisplay::QuotedLiteral) + "\n\n") {
    output = new ThemeTextView("selected file difference", B_DOCUMENT_BACKGROUND_COLOR, B_DOCUMENT_TEXT_COLOR);
    output->MakeEditable(false);
    output->MakeSelectable(true);
    output->SetExplicitMinSize(BSize(400, 160));
    text = new BButton("inspect first selected text difference", B_TRANSLATE("Inspect first text difference…"), new BMessage(kText));
    bytes = new BButton("inspect first selected byte difference", B_TRANSLATE("Inspect first byte difference…"), new BMessage(kBytes));
    BLayoutBuilder::Group<>(this, B_VERTICAL).SetInsets(B_USE_WINDOW_INSETS)
        .Add(new AdaptiveScrollView("selected file difference scroll", output, false))
        .AddGroup(B_HORIZONTAL).Add(text).Add(bytes).AddGlue()
          .Add(new BButton(B_TRANSLATE("Close"), new BMessage(B_QUIT_REQUESTED))).End();
    AddShortcut(B_ESCAPE, B_NO_COMMAND_KEY, new BMessage(B_QUIT_REQUESTED));
    AddShortcut('W', B_COMMAND_KEY, new BMessage(B_QUIT_REQUESTED));
    reader = new PairReadWorker(std::move(pair), BMessenger(this), cancelled);
    if (StartReadWorker(reader))
      Start(kText);
    else
      Display("Could not start file inspection.");
  }

  ~FilePairWindow() override {
    cancelled->store(true);
    RetireReadWorker(reader);
  }

  void MessageReceived(BMessage *message) override {
    if (message->what == kText || message->what == kBytes)
      Start(message->what);
    else if (message->what == kDone && reading) {
      reading = false;
      Display(message->GetString("result", "File inspection returned no result."));
    } else
      WorkingWindow::MessageReceived(message);
  }

private:
  void Display(const char *result) {
    output->SetText((labels + result).c_str());
    output->ScrollTo(0, 0);
    text->SetEnabled(reader && !reading);
    bytes->SetEnabled(reader && !reading);
  }

  void Start(uint32 mode) {
    if (!reader || reading) return;
    reading = reader->PostMessage(mode) == B_OK;
    Display(reading ? "Inspecting the selected files…" : "Could not start file inspection.");
  }
};
}

void OpenSelectedFileInspection(SelectedInspectionPair pair) {
  (new FilePairWindow(std::move(pair)))->Show();
}
}
