// SPDX-License-Identifier: MIT
#pragma once
#include <Message.h>
#include <vector>

// The primary fields remain readable by versions that know only one action.
inline std::vector<BMessage> SelectionLibrary(const BMessage &saved) {
  std::vector<BMessage> actions;
  if (saved.HasInt64("id")) {
    BMessage first(saved);
    first.RemoveName("additional");
    actions.push_back(first);
  }
  BMessage item;
  for (int i=0;i<63 && saved.FindMessage("additional",i,&item)==B_OK;++i) {
    if (!item.HasInt64("id")) continue;
    bool duplicate=false;
    for(const auto &known:actions) duplicate |= known.GetInt64("id",0)==item.GetInt64("id",0);
    if(!duplicate) actions.push_back(item);
  }
  return actions;
}
inline BMessage SaveSelectionLibrary(const std::vector<BMessage> &actions) {
  if(actions.empty()) return BMessage();
  BMessage saved(actions.front());
  for(size_t i=1;i<actions.size();++i) saved.AddMessage("additional",&actions[i]);
  return saved;
}
