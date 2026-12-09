// SPDX-License-Identifier: MIT
#include "RenameReferences.h"
#include "ReadWorker.h"
#include "ThemeTextView.h"
#include <LayoutBuilder.h>
#include <Messenger.h>
#include <ScrollView.h>
#include <Window.h>
#include <memory>
#include <Catalog.h>

#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "RenameReferencesWindow"


namespace Listi {
namespace {
constexpr uint32 kRead = 'rrrd', kResult = 'rrrs';
using ReadReport = std::function<std::string(const std::function<bool()> &)>;
class Reader : public ReadWorker {
  ReadReport readReport;
  BMessenger target;
  std::shared_ptr<std::atomic_bool> closed;
public:
  Reader(ReadReport read, BWindow *window, std::shared_ptr<std::atomic_bool> stop)
      : ReadWorker("project reference reader"), readReport(std::move(read)), target(window), closed(stop) {}
  void MessageReceived(BMessage *m) override {
    if (m->what != kRead) return ReadWorker::MessageReceived(m);
    std::string text;
    try { text = readReport([&]{return !closed->load();}); }
    catch (const std::exception &e) {
      text = std::string("Review not confirmed: ") + e.what() + " No references changed.";
    }
    BMessage result(kResult);
    if (!closed->load() && result.AddString("report",text.c_str()) == B_OK)
      target.SendMessage(&result);
  }
};

class ReferencesWindow : public BWindow {
  BTextView *report;
  ReadWorker *reader = nullptr;
  std::shared_ptr<std::atomic_bool> closed = std::make_shared<std::atomic_bool>(false);
public:
  ReferencesWindow(const char *title, ReadReport read)
      : BWindow(BRect(150,140,870,500),title,B_TITLED_WINDOW,B_AUTO_UPDATE_SIZE_LIMITS) {
    report = new ThemeTextView("reference report",B_DOCUMENT_BACKGROUND_COLOR,B_DOCUMENT_TEXT_COLOR);
    report->MakeEditable(false);
    report->SetText(B_TRANSLATE("Reading project references…"));
    BLayoutBuilder::Group<>(this,B_VERTICAL).SetInsets(8)
        .Add(new BScrollView("reference scroll",report,0,false,true));
    AddShortcut('W', B_COMMAND_KEY, new BMessage(B_QUIT_REQUESTED));
    reader = new Reader(std::move(read),this,closed);
    if (!StartReadWorker(reader) || reader->PostMessage(kRead) != B_OK)
      report->SetText(B_TRANSLATE("Could not start the reference review."));
  }
  ~ReferencesWindow() override { closed->store(true); RetireReadWorker(reader); }
  void MessageReceived(BMessage *m) override {
    if (m->what == kResult) report->SetText(m->GetString("report","Review unavailable."));
    else BWindow::MessageReceived(m);
  }
};
}
void ShowRenameReferences(const BulkRenamePreview &snapshot) {
  (new ReferencesWindow("Rename reference review", [snapshot](const auto &proceed) {
    return ReviewRenameReferences(snapshot, proceed);
  }))->Show();
}
void ShowMoveReferences(const MoveReferenceSelection &selection) {
  (new ReferencesWindow("Move reference review", [selection](const auto &proceed) {
    return ReviewMoveReferences(selection, proceed);
  }))->Show();
}
}
