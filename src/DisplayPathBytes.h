// SPDX-License-Identifier: MIT
#pragma once
#include <string>

namespace Listi {
enum class PathByteDisplay { Readable, QuotedLiteral };
// Escape for single-line display only. Never use this form for lookup.
// Quoted literals expose non-ASCII bytes without depending on text decoding.
inline std::string DisplayPathBytes(const std::string &path,
                                    PathByteDisplay display = PathByteDisplay::Readable) {
  const bool quoted = display == PathByteDisplay::QuotedLiteral;
  std::string result = quoted ? "\"" : "";
  for (unsigned char c : path) {
    switch (c) {
    case '\n': result += "\\n"; break;
    case '\r': result += "\\r"; break;
    case '\t': result += "\\t"; break;
    case '\\': result += "\\\\"; break;
    case '"':
      if (quoted) result += '\\';
      result += char(c);
      break;
    default:
      if (c < 32 || c == 127 || (quoted && c > 127)) {
        constexpr char hex[] = "0123456789abcdef";
        result += "\\x";
        result += hex[c >> 4];
        result += hex[c & 15];
      } else result += char(c);
    }
  }
  if (quoted)
    result += '"';
  return result;
}
}
