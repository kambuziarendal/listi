// SPDX-License-Identifier: MIT
#pragma once
#include <algorithm>
#include <atomic>
#include <stdexcept>
#include <unistd.h>

namespace Listi {
// Reserve only a small share of process descriptors across all preview windows.
class PreviewPinBudget {
public:
  PreviewPinBudget() {
    static const unsigned limit = std::clamp<long>(sysconf(_SC_OPEN_MAX) / 16, 1, 128);
    if (pairs.fetch_add(1) >= limit) {
      --pairs;
      throw std::runtime_error("Live file identity limit reached.");
    }
  }
  PreviewPinBudget(const PreviewPinBudget &) = delete;
  ~PreviewPinBudget() { --pairs; }

private:
  inline static std::atomic<unsigned> pairs{0};
};
}
