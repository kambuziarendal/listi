// SPDX-License-Identifier: MIT
#pragma once
#include "AdaptiveScrollView.h"
#include "NameFilter.h"
#include "PathList.h"
#include "ViewVisibility.h"
#include <StringItem.h>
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
  }
  ~ComparisonMissingRows() override { RemoveRows(); }
  BScrollView *Scroll() const { return scroll; }
  void Clear() {
    names.clear();
    more = false;
    RemoveRows();
    SetViewVisible(scroll, false);
  }
  void Present(const BMessage &message, const char *filter) {
    names.clear();
    const char *name;
    for (int32 i = 0; message.FindString("missing", i, &name) == B_OK; ++i)
      names.emplace_back(name);
    gitSnapshot = message.GetBool("githubSnapshot", false);
    more = message.GetBool("more", false);
    Filter(filter);
  }
  void Filter(const char *filter) {
    RemoveRows();
    for (const auto &name : names)
      if (MatchesNameFilter(name.c_str(), filter))
        AddLabel((gitSnapshot ? "Missing here (GitHub snapshot): " : "Missing here: ") + DisplayPathBytes(name));
    if (more) AddLabel("More missing entries in Compare folders…");
    if (CountItems()) {
      const float height = std::min<int32>(3, CountItems()) * (ItemAt(0)->Height() + 1) + 4;
      scroll->SetExplicitMinSize(BSize(0, height));
      scroll->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, height));
      scroll->InvalidateLayout();
    }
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
  std::vector<std::string> names;
  bool more = false, gitSnapshot = false;
};
}
