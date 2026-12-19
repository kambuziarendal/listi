// SPDX-License-Identifier: MIT
#include "PathListPanel.h"
#include "PathList.h"
#include "FileClipboard.h"
#include "SearchResultsView.h"
#include "PanelTools.h"
#include <Button.h>
#include <LayoutBuilder.h>
#include <ScrollView.h>
#include "WrappedLabel.h"
#include <TextView.h>
#include <Window.h>
#include <atomic>
#include <thread>
#include <Catalog.h>

#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "PathListPanel"


namespace Listi {
namespace {
class PathListPanel : public BGroupView {
  SearchResultsView *rows;
  WrappedLabel *status;
  BTextView *problems;
  BScrollView *scroll;
  BButton *show, *copy, *close;
  SearchHit list;
  std::string folder;
  PathListFormat format;
  std::optional<std::string> inputText;
  bool fromStdin;
  PathListResult result;
  std::atomic<bool> cancelled{false};
  std::thread worker;
public:
  PathListPanel(BMessenger owner, int32 pane, SearchHit file, std::string root, PathListFormat encoding, std::optional<std::string> text, bool commandInput)
      : BGroupView("imported path list", B_VERTICAL), list(std::move(file)), folder(std::move(root)), format(encoding), inputText(std::move(text)), fromStdin(commandInput) {
    rows = new SearchResultsView(owner, pane, true);
    status = new WrappedLabel("import status", B_TRANSLATE("Reading path list…"));
    problems = new BTextView("import problems");
    problems->MakeEditable(false);
    scroll = new BScrollView("unresolved entries", problems, 0, false, true);
    scroll->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, 100));
    scroll->Hide();
    show = new BButton(B_TRANSLATE("Show original"), new BMessage(kShowSearchResult));
    show->SetEnabled(false);
    copy = new BButton(B_TRANSLATE("Copy references"), new BMessage('ipcp'));
    copy->SetEnabled(false);
    BMessage *dismiss = new BMessage(kClosePanelPage);
    dismiss->AddInt32("pane", pane);
    dismiss->AddInt32("closingPage", int32(PanelPage::Imported));
    close = new BButton("Close list", "×", dismiss);
    close->SetToolTip(B_TRANSLATE("Close list"));
    BLayoutBuilder::Group<>(this).AddGroup(B_HORIZONTAL).Add(status).Add(close).End()
        .Add(rows).Add(scroll)
        .AddGroup(B_HORIZONTAL).Add(show).Add(copy).AddGlue().End();
  }
  void AllAttached() override {
    BGroupView::AllAttached();
    rows->SetReceiver(this);
    show->SetTarget(this);
    copy->SetTarget(this);
    BindPanelClose(*close, *this);
    try {
      worker = std::thread([this, target = BMessenger(this)] {
        try {
          auto stop = [this] { return cancelled.load(); };
          result = inputText ? ResolvePastedPaths(*inputText, folder, stop, format) : ReadPathList(list, folder, format, stop);
        }
        catch (const std::exception &e) { result.incomplete = e.what(); }
        BMessage done('ipdn');
        target.SendMessage(&done, static_cast<BHandler *>(nullptr), 1000000);
      });
    } catch (const std::exception &e) { status->SetMessage(e.what()); }
  }
  ~PathListPanel() override {
    cancelled = true;
    if (worker.joinable()) worker.join();
  }
  void MessageReceived(BMessage *m) override {
    switch (m->what) {
    case 'ipdn': {
      if (!worker.joinable()) return;
      worker.join();
      for (const auto &hit : result.hits) rows->Add(hit);
      std::string summary = result.incomplete.empty() ? "List read: " : "Incomplete list: " + result.incomplete + " ";
      summary += std::to_string(result.hits.size()) + " available, " +
                 std::to_string(result.problems.size()) + " unresolved.";
      if (inputText && !fromStdin) {
        summary += " Source: clipboard.";
      } else {
        if (!inputText) summary += "\nSource list: " + DisplayPathBytes(list.path);
        if (fromStdin) summary += " Source: standard input.";
        summary += " Producer status unknown.";
        summary += format == PathListFormat::Lines ? " Format: LF." : " Format: NUL.";
      }
      summary += "\nWorking folder: " + DisplayPathBytes(folder);
      status->SetMessage(summary.c_str());
      if (!result.problems.empty()) {
        std::string details;
        for (const auto &line : result.problems) details += line + "\n";
        problems->SetText(details.c_str());
        scroll->Show();
      }
      break;
    }
    case kSearchResultPicked:
      show->SetEnabled(rows->SelectedHit() != nullptr);
      copy->SetEnabled(rows->CurrentSelection() != nullptr);
      break;
    case 'ipcp': {
      std::vector<std::string> paths;
      std::map<std::string, NodeIdentity> expected;
      for (const auto &hit : rows->SelectedHits()) {
        paths.push_back(hit.path);
        expected.emplace(hit.path, NodeIdentity{int32(hit.device), hit.node});
      }
      try { PutFileClipboard(paths, false, be_clipboard, expected); }
      catch (const std::exception &e) { status->SetMessage(e.what()); }
      break;
    }
    case kShowSearchResult:
      if (auto *hit = rows->SelectedHit()) rows->ShowOriginal(*hit);
      break;
    default: BGroupView::MessageReceived(m);
    }
  }
};
}
BView *CreatePathListPanel(BMessenger owner, int32 pane, SearchHit list, std::string folder, PathListFormat format, std::optional<std::string> text, bool fromStdin) {
  return new PathListPanel(owner, pane, std::move(list), std::move(folder), format, std::move(text), fromStdin);
}
}
