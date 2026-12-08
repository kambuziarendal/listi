// SPDX-License-Identifier: MIT
#pragma once
#include <MessageFilter.h>
#include <functional>

class BView;

namespace Listi {
class WindowKeyFilter : public BMessageFilter {
public:
  static char TabShortcut(uint32 action, BView *focus);
  static int CommanderFunctionKey(uint32 action, BView *focus);
  static const char *DeleteShortcut(uint32 action);
  static bool CanUseDeleteShortcut(uint32 action, BView *focus);
  using FileKeyAction = std::function<bool(uint32, BView *)>;
  WindowKeyFilter(const bool &commanderKeys, FileKeyAction fileKeyAction);
  filter_result Filter(BMessage *message, BHandler **target) override;

private:
  const bool &commanderKeys;
  FileKeyAction fileKeyAction;
};
} // namespace Listi
