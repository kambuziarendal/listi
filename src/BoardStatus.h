// SPDX-License-Identifier: MIT
#pragma once

#include <array>
#include <string_view>

namespace Listi {
inline constexpr char kBoardStatus[] = "Listi:Status";
inline constexpr std::array<const char *, 3> kBoardLanes{"Draft", "In review", "Done"};
inline constexpr unsigned kSetBoardStatus = 'fbSt';

inline int NamedBoardLane(std::string_view name) {
  for (size_t i = 0; i < kBoardLanes.size(); ++i)
    if (name == kBoardLanes[i])
      return int(i);
  return -1;
}
}
