// SPDX-License-Identifier: MIT
#pragma once
#include "FileSearch.h"
#include <GroupView.h>
class BTextControl;
class BButton;
class BStringView;

namespace Listi {
constexpr uint32 kPreviewBuiltQuery = 'qbpr', kDiscardSimilar = 'qbds';
class QueryBuilder : public BGroupView {
public:
  QueryBuilder();
  void AllAttached() override;
  void MessageReceived(BMessage *) override;
  void DiscardSuggestion();
  void FromFile(const std::string &path, int64 device, int64 inode);
  SearchRequest Criteria() const;
private:
  BTextControl *phrase, *type, *threshold, *from, *through;
  BButton *review, *preview, *discard;
  BGroupView *phraseControls;
  BStringView *feedback, *units;
  std::string reviewed;
  bool similar = false;
  void SimilarMode(bool);
  void EnableDraft(bool);
};
}
