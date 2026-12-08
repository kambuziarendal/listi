// SPDX-License-Identifier: MIT
#pragma once
#include "AdaptiveScrollView.h"
#include "QuickNameFilter.h"
#include "PathList.h"
#include "ViewVisibility.h"
#include <StringItem.h>
#include <StringView.h>
#include <ctime>
#include <vector>

namespace Listi {
// A separate, inert list: no real row indices, local paths, refs, selection
// messages, context menus or drag payloads can enter the file action model.
class ComparisonMissingRows : public BListView {
public:
  ComparisonMissingRows() : BListView("comparison missing rows", B_SINGLE_SELECTION_LIST,
                                      B_WILL_DRAW | B_FRAME_EVENTS) {
    scroll = new AdaptiveScrollView("comparison missing entries", this, false);
    scroll->Hide();
    stamp = new BStringView("ftp comparison time", "");
    stamp->Hide();
  }
  ~ComparisonMissingRows() override { RemoveRows(); }
  BScrollView *Scroll() const { return scroll; }
  BStringView *TimeLabel() const { return stamp; }
  void Clear() {
    names.clear();
    more = false;
    ftpSnapshot = false;
    SetViewVisible(stamp, false);
    RemoveRows();
    SetViewVisible(scroll, false);
  }
  void Present(const BMessage &message, const QuickNameFilter &filter) {
    names.clear();
    const char *name;
    for (int32 i = 0; message.FindString("missing", i, &name) == B_OK; ++i)
      names.emplace_back(name);
    gitSnapshot = message.GetBool("githubSnapshot", false);
    ftpSnapshot = message.HasInt64("ftpCompared");
    if (ftpSnapshot) {
      const time_t compared = message.GetInt64("ftpCompared", 0);
      struct tm local;
      char date[100];
      if (!localtime_r(&compared, &local) ||
          !strftime(date, sizeof(date), "FTP comparison: %Y-%m-%d %H:%M:%S (local time)", &local)) {
        Clear();
        return;
      }
      stamp->SetText(date);
    }
    more = message.GetBool("more", false);
    Filter(filter);
  }
  void Filter(const QuickNameFilter &filter) {
    RemoveRows();
    const char *prefix = ftpSnapshot ? "Missing here (FTP snapshot): " :
                         gitSnapshot ? "Missing here (GitHub snapshot): " : "Missing here: ";
    for (const auto &name : names)
      if (filter.Matches(name))
        AddLabel(prefix + DisplayPathBytes(name));
    if (more) AddLabel("More missing entries in Compare folders…");
    if (CountItems()) {
      const float height = std::min<int32>(3, CountItems()) * (ItemAt(0)->Height() + 1) + 4;
      scroll->SetExplicitMinSize(BSize(0, height));
      scroll->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, height));
      scroll->InvalidateLayout();
    }
    SetViewVisible(stamp, ftpSnapshot && CountItems() != 0);
    SetViewVisible(scroll, CountItems() != 0);
  }
  void MessageReceived(BMessage *message) override {
    if (!message->WasDropped()) BListView::MessageReceived(message);
  }
  void MouseDown(BPoint) override {}
  void KeyDown(const char *, int32) override {}
  bool InitiateDrag(BPoint, int32, bool) override { return false; }
  status_t Invoke(BMessage * = nullptr) override { return B_NOT_ALLOWED; }
private:
  void AddLabel(const std::string &text) {
    auto item = new BStringItem(text.c_str());
    item->SetEnabled(false); // Native disabled text tint in both themes.
    if (!AddItem(item)) delete item;
  }
  void RemoveRows() {
    while (CountItems()) delete RemoveItem(CountItems() - 1);
  }
  AdaptiveScrollView *scroll;
  BStringView *stamp;
  std::vector<std::string> names;
  bool more = false, gitSnapshot = false, ftpSnapshot = false;
};
}
