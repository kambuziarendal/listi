// SPDX-License-Identifier: MIT
#pragma once
#include <algorithm>
#include <string_view>

namespace Listi {
// For valid UTF-8, return the largest complete prefix within a byte budget.
inline size_t Utf8PrefixBytes(std::string_view text, size_t limit) {
  size_t keep = std::min(text.size(), limit);
  while (keep < text.size() && keep > 0 &&
         (static_cast<unsigned char>(text[keep]) & 0xc0) == 0x80)
    --keep;
  return keep;
}
}
