// SPDX-License-Identifier: MIT
#pragma once

#include <cmath>
#include <cstddef>

namespace Listi {
inline void BoardColumn(float width, size_t count, size_t lane,
                        float *left, float *right) {
  const float span = (width + 1) / count;
  *left = std::floor(span * lane);
  *right = std::floor(span * (lane + 1)) - 1;
}

inline int BoardLaneAt(float width, size_t count, float x) {
  for (size_t lane = 0; lane < count; ++lane) {
    float left, right;
    BoardColumn(width, count, lane, &left, &right);
    if (x >= left && x <= right)
      return int(lane);
  }
  return -1;
}
}
