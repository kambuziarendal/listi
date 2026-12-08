// SPDX-License-Identifier: MIT
#pragma once
#include <cstdint>

// NamePattern uses the UTF-8 decoder in NameFilter.h, not its Haiku case
// folding. Leave these undefined so a new dependency fails at link time.
class BUnicodeChar {
public:
  static uint32_t ToLower(uint32_t);
  static void ToUTF8(uint32_t, char **);
};
