// SPDX-License-Identifier: MIT
#pragma once
#include <cmath>
#include <cstdint>

namespace Listi {
// Some Media Kit readers return container ticks instead of microseconds.
// Preserve usable timestamps (including variable rates); fall back only
// when the entire timeline is implausibly short for the decoded frame.
inline int64_t VideoFrameTime(int64_t timestamp, int64_t frame, double rate) {
  if (frame <= 0 || !std::isfinite(rate) || rate < 1 || rate > 120) return timestamp;
  const double nominal = frame * 1000000.0 / rate;
  if (nominal >= double(INT64_MAX) || timestamp >= nominal / 8) return timestamp;
  return int64_t(nominal);
}
}
