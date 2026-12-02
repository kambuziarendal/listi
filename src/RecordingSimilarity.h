// SPDX-License-Identifier: MIT
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>
#include <string>

namespace Listi {
struct AcousticPrint {
  double seconds = 0;
  std::vector<uint32_t> words;
  std::string format;
};

// Chromaprint subfingerprints cover about 124 ms each. Allow a small encoder
// delay but require agreement over essentially the entire sampled interval.
inline bool PossibleRecordingMatch(const AcousticPrint& a, const AcousticPrint& b) {
  const int an = int(a.words.size()), bn = int(b.words.size());
  if (std::min(an, bn) < 24 || std::abs(an - bn) > 8 ||
      std::abs(a.seconds - b.seconds) > 2)
    return false;
  for (int shift : {0, -1, 1, -2, 2, -3, 3, -4, 4}) {
    const int beginA = std::max(0, shift), beginB = std::max(0, -shift);
    const int count = std::min(an - beginA, bn - beginB);
    const int limit = count * 32 * 8 / 100;
    int errors = 0;
    for (int i = 0; i < count && errors <= limit; ++i)
      errors += __builtin_popcount(a.words[beginA + i] ^ b.words[beginB + i]);
    if (errors <= limit)
      return true;
  }
  return false;
}
}
