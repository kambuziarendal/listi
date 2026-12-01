// SPDX-License-Identifier: MIT
#pragma once
#include <MessageFilter.h>
#include <functional>

class BView;

namespace Listi {
class WindowKeyFilter : public BMessageFilter {
public:
  using CommanderAction = std::function<bool(uint32, BView *)>;
  explicit WindowKeyFilter(CommanderAction commanderAction);
  filter_result Filter(BMessage *message, BHandler **target) override;

private:
  CommanderAction commanderAction;
};
} // namespace Listi
