// SPDX-License-Identifier: MIT
#pragma once
#include <MessageFilter.h>
#include <functional>

class BView;

namespace Listi {
class WindowKeyFilter : public BMessageFilter {
public:
  static char TabShortcut(uint32 action, BView *focus);
  static const char *DeleteShortcut(uint32 action);
  static bool CanUseDeleteShortcut(uint32 action, BView *focus);
  using FileKeyAction = std::function<bool(uint32, BView *)>;
  explicit WindowKeyFilter(FileKeyAction fileKeyAction);
  filter_result Filter(BMessage *message, BHandler **target) override;

private:
  FileKeyAction fileKeyAction;
};
} // namespace Listi
