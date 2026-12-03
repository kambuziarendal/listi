// SPDX-License-Identifier: MIT
#pragma once
#include <MessageFilter.h>

class BView;

namespace Listi {
class WindowKeyFilter : public BMessageFilter {
public:
  static char TabShortcut(uint32 action, BView *focus);
  WindowKeyFilter();
  filter_result Filter(BMessage *message, BHandler **target) override;
};
} // namespace Listi
