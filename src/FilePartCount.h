// SPDX-License-Identifier: MIT
#pragma once
#include <cstdint>

namespace Listi {
inline constexpr uint64_t MaxParts = 10000;
// Callers validate the part size before counting.
inline uint64_t CountFileParts(uint64_t total, uint64_t partSize) {
  return total / partSize + (total % partSize != 0);
}
}
