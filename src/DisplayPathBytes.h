// SPDX-License-Identifier: MIT
#pragma once
#include <string>

namespace Listi {
// Escape a path for single-line display only. Never use this form for lookup.
inline std::string DisplayPathBytes(const std::string &path) {
  std::string result;
  for (unsigned char c : path) {
    switch (c) {
    case '\n': result += "\\n"; break;
    case '\r': result += "\\r"; break;
    case '\t': result += "\\t"; break;
    case '\\': result += "\\\\"; break;
    default:
      if (c < 32 || c == 127) {
        constexpr char hex[] = "0123456789abcdef";
        result += "\\x";
        result += hex[c >> 4];
        result += hex[c & 15];
      } else result += char(c);
    }
  }
  return result;
}
}
