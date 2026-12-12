// SPDX-License-Identifier: MIT
#pragma once
#include <initializer_list>
#include <string>
#include <utility>

namespace Listi {
// Fills %name% placeholders in one pass, so inserted text (paths, errors) is
// never scanned again. Unknown placeholders stay as written, which keeps a
// translation with a typo visible instead of silently dropping text.
inline std::string FillTemplate(
    const std::string &text,
    std::initializer_list<std::pair<const char *, std::string>> values) {
  std::string out;
  size_t at = 0;
  while (at < text.size()) {
    if (text[at] == '%') {
      const size_t end = text.find('%', at + 1);
      if (end != std::string::npos) {
        const std::string name = text.substr(at, end - at + 1);
        bool found = false;
        for (const auto &value : values)
          if (name == value.first) {
            out += value.second;
            at = end + 1;
            found = true;
            break;
          }
        if (found) continue;
      }
    }
    out += text[at++];
  }
  return out;
}
} // namespace Listi
