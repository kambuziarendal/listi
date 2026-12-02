// SPDX-License-Identifier: MIT
#pragma once
#include <cstdint>
#include <string_view>

namespace Listi {
inline bool ValidPlainUtf8(std::string_view text) {
  // Reject malformed UTF-8 and invisible control characters, except text layout.
  for (size_t i = 0; i < text.size();) {
    uint8_t c = text[i++];
    if (c < 0x80) {
      if ((c < 32 && c != '\n' && c != '\r' && c != '\t') || c == 127)
        return false;
      continue;
    }
    unsigned count;
    uint32_t code, min;
    if (c >= 0xc2 && c <= 0xdf) {
      count = 1;
      code = c & 31;
      min = 0x80;
    } else if (c >= 0xe0 && c <= 0xef) {
      count = 2;
      code = c & 15;
      min = 0x800;
    } else if (c >= 0xf0 && c <= 0xf4) {
      count = 3;
      code = c & 7;
      min = 0x10000;
    } else
      return false;
    if (i + count > text.size())
      return false;
    while (count--) {
      uint8_t next = text[i++];
      if ((next & 0xc0) != 0x80)
        return false;
      code = (code << 6) | (next & 63);
    }
    if (code < min || code > 0x10ffff || (code >= 0xd800 && code <= 0xdfff))
      return false;
  }
  return true;
}
}
