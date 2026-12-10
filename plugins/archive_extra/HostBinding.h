// SPDX-License-Identifier: MIT
#pragma once
#include "PluginApi.h"

namespace Listi {
// Makes one call's host services current on this thread.
class HostBinding {
  const ListiHostV1 *previous;
public:
  explicit HostBinding(const ListiHostV1 *);
  ~HostBinding();
};
}
