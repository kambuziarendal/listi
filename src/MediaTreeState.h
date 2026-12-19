// SPDX-License-Identifier: MIT
#pragma once
#include <cmath>

namespace Listi {
// Keep user intent separate from temporary layout constraints.
struct MediaTreeState {
  bool shown = true;
  bool enabled = true;
  float share = 0.32f;

  void Restore(bool visible, float ratio) {
    enabled = visible;
    share = MediaTreeState{}.share;
    Remember(ratio, 1 - ratio);
  }

  void Remember(float left, float right) {
    if (!(left > 0 && right > 0))
      return;
    const float ratio = left / (left + right);
    if (ratio > 0 && ratio < 1)
      share = ratio;
  }

  bool Update(bool fits) {
    const bool previous = shown;
    shown = fits && enabled;
    return previous != shown;
  }

  bool Fits(float width, float contentMinimum, float divider) const {
    return std::isfinite(width) && width >= 110 + divider + contentMinimum;
  }
};
}
