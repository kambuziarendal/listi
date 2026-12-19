// SPDX-License-Identifier: MIT
#pragma once
#include "DisplayPathBytes.h"
#include <ListView.h>
#include <StringItem.h>
#include <functional>
#include <memory>
#include <optional>
#include <vector>

namespace Listi {
// Row zero means no restriction. An untagged row is a distinct, empty key.
class MusicFacetList final : public BListView {
  std::vector<std::string> keys;
  bool updating = false;
public:
  explicit MusicFacetList(const char* name) : BListView(name) {}
  std::function<void(std::optional<std::string>)> changed;

  ~MusicFacetList() override {
    updating = true;
    ClearItems();
  }
  void SelectionChanged() override {
    BListView::SelectionChanged();
    const auto i=CurrentSelection();
    if (updating || !changed) return;
    if (i<0) {
      if (CountItems()) Select(0);
      return;
    }
    if (size_t(i)>keys.size()) return;
    changed(i ? std::optional<std::string>(keys[i-1]) : std::nullopt);
  }
  void Populate(const std::vector<std::string>& values,
                const std::optional<std::string>& selected,
                const char* all, const char* unknown,
                const std::vector<std::string>* labels=nullptr) {
    updating = true;
    ClearItems();
    keys.clear();
    auto add=[&](const std::string& name) {
      auto item=std::make_unique<BStringItem>(name.c_str());
      if (!AddItem(item.get())) return false;
      item.release();
      return true;
    };
    int32 keep=0;
    if (add(std::string(all)+"  ("+std::to_string(values.size())+")")) {
      for (const auto& key:values) {
        const auto& label=labels ? labels->at(keys.size()) : key;
        if (!add(label.empty() ? std::string("— ")+unknown : DisplayPathBytes(label))) break;
        keys.push_back(key);
        if (selected && *selected==key) keep=int32(keys.size());
      }
      Select(keep);
      ScrollToSelection();
    }
    updating = false;
  }
private:
  void ClearItems() {
    while (CountItems()) delete RemoveItem(CountItems()-1);
  }
};
}
