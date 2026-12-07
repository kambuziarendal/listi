// SPDX-License-Identifier: MIT
#include "QuickNameWindow.h"
#include "Common.h"
#include "DisplayPathBytes.h"
#include "FileSearch.h"
#include "MainWindow.h"
#include "SearchWorker.h"
#include "UnavailableVolume.h"
#include <Button.h>
#include <Catalog.h>
#include <CheckBox.h>
#include <FindDirectory.h>
#include <LayoutBuilder.h>
#include <MessageRunner.h>
#include <OutlineListView.h>
#include <Path.h>
#include <ScrollView.h>
#include <StringItem.h>
#include <StringView.h>
#include <TextControl.h>
#include <TextView.h>
#include <Window.h>
#include <algorithm>
#include <vector>

#define B_TRANSLATION_CONTEXT "Find file by name"

namespace Listi {
const char *QuickNameLabel() { return B_TRANSLATE("Find file by name…"); }
namespace {
constexpr uint32 kChanged = 'qnch', kStart = 'qnst', kTree = 'qntr',
                 kOpen = 'qnop', kReveal = 'qnrv', kSelected = 'qnsl',
                 kDelivery = 'qndl';

class FileItem : public BStringItem {
public:
  const SearchHit hit;
  FileItem(const std::string &text, uint32 level, const SearchHit &file)
      : BStringItem(text.c_str(), level), hit(file) {}
};

class QuickNameWindow : public BWindow {
  BMessenger owner;
  int32 pane;
  std::string home, current, scope, expression;
  BTextControl *input;
  BCheckBox *useCurrent, *tree;
  BOutlineListView *list;
  BStringView *where, *status;
  BButton *reveal;
  std::shared_ptr<std::atomic<int64>> generation = std::make_shared<std::atomic<int64>>(0);
  std::shared_ptr<std::atomic<int64>> failure = std::make_shared<std::atomic<int64>>(-1);
  ReadWorker *worker = nullptr;
  std::unique_ptr<BMessageRunner> timer;
  ScanRows rows;
  std::vector<SearchHit> hits;
  bool ready = false;

  const std::string &Scope() const { return useCurrent->Value() ? current : home; }

  bool Current(const BMessage &message) const {
    return message.GetInt64("serial", -1) == generation->load() &&
           expression == input->Text() && scope == Scope();
  }

  FileItem *Selected() const {
    return dynamic_cast<FileItem *>(list->ItemAt(list->CurrentSelection()));
  }

  void ClearList() {
    for (int32 i = list->FullListCountItems() - 1; i >= 0; --i)
      delete list->RemoveItem(i);
    reveal->SetEnabled(false);
  }

  void Restart() {
    const auto serial = ++*generation;
    timer.reset();
    ready = false;
    ClearList();
    hits.clear();
    rows = {};
    scope = Scope();
    expression = input->Text();
    where->SetText(DisplayPathBytes(scope).c_str());
    where->SetToolTip(where->Text());
    if (expression.empty()) {
      status->SetText(B_TRANSLATE("Type part of a filename."));
      return;
    }
    status->SetText(B_TRANSLATE("Searching…"));
    BMessage start(kStart);
    start.AddInt64("serial", serial);
    timer.reset(new BMessageRunner(BMessenger(this), &start, 150000, 1));
    if (timer->InitCheck() != B_OK)
      status->SetText(B_TRANSLATE("Could not schedule the search."));
  }

  void Search() {
    if (!worker) {
      worker = NewSearchWorker(BMessenger(this), generation, failure);
      StartReadWorker(worker);
    }
    BMessage request(kSearchStart);
    BMessage check(kDelivery);
    check.AddInt64("serial", generation->load());
    timer.reset(new BMessageRunner(BMessenger(this), &check, 250000));
    if (!worker || timer->InitCheck() != B_OK ||
        request.AddInt64("serial", generation->load()) != B_OK ||
        request.AddBool("indexedName", true) != B_OK ||
        request.AddString("root", scope.c_str()) != B_OK ||
        request.AddString("expression", expression.c_str()) != B_OK ||
        worker->PostMessage(&request) != B_OK) {
      timer.reset();
      status->SetText(B_TRANSLATE("Could not start the search."));
    }
  }

  void Render() {
    const auto *selected = Selected();
    const std::string selectedPath = selected ? selected->hit.path : "";
    ClearList();
    std::string lastParent;
    const bool grouped = tree->Value();
    for (const auto &hit : hits) {
      const auto slash = hit.path.rfind('/');
      const auto parent = hit.path.substr(0, slash ? slash : 1);
      auto name = DisplayPathBytes(hit.path.substr(slash + 1));
      if (grouped && parent != lastParent) {
        list->AddItem(new BStringItem(DisplayPathBytes(parent).c_str()));
        lastParent = parent;
      }
      if (!grouped)
        name += "    " + DisplayPathBytes(parent);
      auto *item = new FileItem(name, grouped ? 1 : 0, hit);
      if (list->AddItem(item)) {
        if (hit.path == selectedPath && !selectedPath.empty()) {
          list->Select(list->IndexOf(item));
          list->ScrollToSelection();
        }
      } else
        delete item;
    }
  }

  void Act(bool showFolder) {
    auto *file = Selected();
    if (!ready || !file || expression != input->Text() || scope != Scope())
      return;
    if (InterruptedVolumes().Contains(file->hit.path) || !SameSearchEntry(file->hit)) {
      status->SetText(B_TRANSLATE("This file changed or disappeared. Search again."));
      return;
    }
    BMessage action(showFolder ? kRevealSearch : kOpenPaths);
    if (action.AddString("path", file->hit.path.c_str()) != B_OK ||
        (showFolder && (action.AddInt32("pane", pane) != B_OK ||
                        action.AddInt64("device", file->hit.device) != B_OK ||
                        action.AddInt64("node", file->hit.node) != B_OK)) ||
        (!showFolder && action.AddString("mode", "system") != B_OK) ||
        owner.SendMessage(&action, (BHandler *)nullptr, 0) != B_OK)
      status->SetText(B_TRANSLATE("The request could not be sent."));
  }

public:
  QuickNameWindow(BMessenger receiver, int32 side, const char *userHome, const char *folder)
      : BWindow(BRect(110, 100, 900, 565), B_TRANSLATE("Find file by name"), B_TITLED_WINDOW,
                B_AUTO_UPDATE_SIZE_LIMITS),
        owner(receiver), pane(side), home(userHome), current(folder) {
    input = new BTextControl("filename", B_TRANSLATE("Filename:"), "", nullptr);
    input->TextView()->SetMaxBytes(B_FILE_NAME_LENGTH - 1);
    input->SetModificationMessage(new BMessage(kChanged));
    useCurrent = new BCheckBox("current folder", B_TRANSLATE("Use current folder"), new BMessage(kChanged));
    tree = new BCheckBox("group by folder", B_TRANSLATE("Group by folder"), new BMessage(kTree));
    where = new BStringView("search scope", DisplayPathBytes(home).c_str());
    where->SetTruncation(B_TRUNCATE_MIDDLE);
    status = new BStringView("search status", B_TRANSLATE("Type part of a filename."));
    status->SetTruncation(B_TRUNCATE_END);
    reveal = new BButton("show original", B_TRANSLATE("Show Original"), new BMessage(kReveal));
    reveal->SetEnabled(false);
    list = new BOutlineListView("filename matches");
    list->SetInvocationMessage(new BMessage(kOpen));
    list->SetSelectionMessage(new BMessage(kSelected));
    auto *scroll = new BScrollView("matches scroll", list, 0, false, true);
    scroll->SetExplicitMinSize(BSize(400, 150));
    BLayoutBuilder::Group<>(this, B_VERTICAL, 6).SetInsets(8)
        .Add(input).AddGroup(B_HORIZONTAL, 8).Add(useCurrent).Add(where).AddGlue()
        .Add(tree).End().Add(scroll)
        .AddGroup(B_HORIZONTAL, 8).Add(status).AddGlue().Add(reveal).End();
    AddShortcut('W', B_COMMAND_KEY, new BMessage(B_QUIT_REQUESTED));
    input->MakeFocus(true);
  }

  ~QuickNameWindow() override {
    ++*generation;
    timer.reset();
    RetireReadWorker(worker);
    ClearList();
  }

  void DispatchMessage(BMessage *m, BHandler *handler) override {
    if (m->what == B_KEY_DOWN && CurrentFocus() == input->TextView() &&
        m->GetInt32("raw_char", 0) == B_DOWN_ARROW && ready &&
        expression == input->Text() && scope == Scope()) {
      for (int32 i = 0; i < list->CountItems(); ++i) {
        if (dynamic_cast<FileItem *>(list->ItemAt(i))) {
          list->MakeFocus();
          list->Select(i);
          list->ScrollToSelection();
          break;
        }
      }
      return;
    }
    BWindow::DispatchMessage(m, handler);
  }

  void MessageReceived(BMessage *message) override {
    switch (message->what) {
    case kQuickName:
      current = message->GetString("folder", "");
      pane = message->GetInt32("pane", pane);
      useCurrent->SetValue(B_CONTROL_OFF);
      Restart();
      Activate();
      input->MakeFocus(true);
      input->TextView()->SelectAll();
      break;
    case kChanged: Restart(); break;
    case kStart: if (Current(*message)) Search(); break;
    case kDelivery:
      if (Current(*message) && failure->load() == generation->load()) {
        timer.reset();
        status->SetText(B_TRANSLATE("Incomplete: could not deliver search results."));
      }
      break;
    case kSearchBegin: break;
    case kSearchRows:
      if (Current(*message))
        rows.Read(*message, "hit", [&](const BMessage &item) {
          hits.push_back({item.GetString("path", ""), item.GetInt64("device", -1),
                          item.GetInt64("node", -1)});
        });
      break;
    case kSearchDone:
      if (Current(*message)) {
        timer.reset();
        const auto issue = SearchSnapshotIssue(*message, rows);
        std::sort(hits.begin(), hits.end(), [](const SearchHit &a, const SearchHit &b) {
          // Parent first so each folder forms one contiguous branch.
          auto aEnd = a.path.rfind('/'), bEnd = b.path.rfind('/');
          const auto parents = a.path.compare(0, aEnd, b.path, 0, bEnd);
          return parents ? parents < 0 : a.path < b.path;
        });
        ready = true;
        Render();
        std::string text = B_TRANSLATE("Matches:");
        text += " " + std::to_string(hits.size());
        if (!issue.empty())
          text += std::string(". ") + B_TRANSLATE("Incomplete:") + " " + issue;
        status->SetText(text.c_str());
        status->SetToolTip(text.c_str());
      }
      break;
    case kTree: if (ready) Render(); break;
    case kSelected: reveal->SetEnabled(ready && Selected()); break;
    case kOpen: Act(false); break;
    case kReveal: Act(true); break;
    default: BWindow::MessageReceived(message); break;
    }
  }
};
}

void OpenQuickName(BMessenger owner, BMessenger &window, int32 pane, const char *currentFolder) {
  BMessage reopen(kQuickName);
  reopen.AddString("folder", currentFolder);
  reopen.AddInt32("pane", pane);
  if (window.IsValid() && window.SendMessage(&reopen) == B_OK)
    return;
  BPath home;
  if (find_directory(B_USER_DIRECTORY, &home) != B_OK) {
    PostMainWindowNotice(B_TRANSLATE("Could not find the home folder."));
    return;
  }
  auto *opened = new QuickNameWindow(owner, pane, home.Path(), currentFolder);
  window = BMessenger(opened);
  opened->Show();
}
}
