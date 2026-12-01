// SPDX-License-Identifier: MIT
#pragma once
#include "FileSearch.h"
#include <GroupView.h>
class BTextControl;
class BButton;
class BStringView;

namespace Listi {
constexpr uint32 kPreviewBuiltQuery = 'qbpr';
class QueryBuilder : public BGroupView {
public:
  QueryBuilder();
  void AllAttached() override;
  void MessageReceived(BMessage *) override;
  SearchRequest Criteria() const;
private:
  BTextControl *phrase, *type, *threshold, *from, *through;
  BButton *review, *preview;
  BStringView *feedback;
  std::string reviewed;
  void EnableDraft(bool);
};
}
