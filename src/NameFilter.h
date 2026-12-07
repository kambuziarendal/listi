// SPDX-License-Identifier: MIT
#pragma once
#include <UnicodeChar.h>
#include <string>
#include <string_view>

namespace Listi {
enum class NameFilterMode { Literal, Glob, Regex };

// Treat a malformed byte as a distinct literal, without reading past a name or
// conflating it with another invalid filename.
inline char32_t NextNameCharacter(std::string_view &text) {
  const auto lead = static_cast<unsigned char>(text.front());
  text.remove_prefix(1);
  if (lead < 0x80)
    return lead;
  const unsigned width = lead < 0xc2 || lead > 0xf4 ? 0 :
                         lead < 0xe0 ? 2 : lead < 0xf0 ? 3 : 4;
  const char32_t invalid = 0x110000 + lead;
  if (!width || text.size() < width - 1)
    return invalid;
  char32_t code = lead & (0x7f >> width);
  for (unsigned i = 0; i < width - 1; ++i) {
    const auto byte = static_cast<unsigned char>(text[i]);
    if ((byte & 0xc0) != 0x80)
      return invalid;
    code = (code << 6) | (byte & 0x3f);
  }
  if ((width == 3 && code < 0x800) || (width == 4 && code < 0x10000) ||
      (code >= 0xd800 && code <= 0xdfff) || code > 0x10ffff)
    return invalid;
  text.remove_prefix(width - 1);
  return code;
}

inline std::string FoldName(std::string_view text) {
  std::string result;
  result.reserve(text.size());
  while (!text.empty()) {
    const auto code = NextNameCharacter(text);
    if (code < 128)
      result += char(code >= 'A' && code <= 'Z' ? code + ('a' - 'A') : code);
    else if (code > 0x10ffff)
      result += char(code - 0x110000);
    else {
      char buffer[4];
      char *end = buffer;
      BUnicodeChar::ToUTF8(BUnicodeChar::ToLower(code), &end);
      result.append(buffer, end);
    }
  }
  return result;
}

// Literal name filtering, never shell expansion or a recursive search.
inline bool MatchesNameFilter(const char *name, const char *filter,
                              bool parent = false) {
  return parent || !filter[0] || FoldName(name).find(FoldName(filter)) != std::string::npos;
}
}
