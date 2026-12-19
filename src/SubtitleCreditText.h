// SPDX-License-Identifier: MIT
#pragma once
#include <algorithm>
#include <string>
#include <string_view>

namespace Listi {
// Only show rights and credit lines in the provider-added first NOTE, not
// arbitrary caption text. The full source links remain in the saved VTT.
inline std::string SubtitleCreditText(std::string_view text) {
  const auto start = text.find("\nNOTE ");
  if (start == text.npos) return {};
  text.remove_prefix(start + 1);
  std::string credits;
  while (!text.empty()) {
    auto end = text.find('\n');
    auto line = text.substr(0, end);
    if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
    if (line.empty()) break;
    if (line.find("NOTE Subtitle text by Wikimedia Commons contributors.") == 0)
      credits += "\nSubtitle text by Wikimedia Commons contributors.";
    else if (line.find("Credited creator: ") == 0 || line.find("Item rights link: ") == 0 ||
             line.find("Item rights: ") == 0 || line.find("Commons text license: ") == 0 ||
             line.find("Subtitle creator: ") == 0 || line.find("Subtitle rights link: ") == 0 ||
             line.find("Subtitle rights: ") == 0 || line == "No rights information supplied by the item.") {
      constexpr size_t maxPreview = 180;
      size_t keep = std::min(line.size(), maxPreview);
      // Avoid splitting a multibyte character in long provider declarations.
      while (keep < line.size() && (static_cast<unsigned char>(line[keep]) & 0xc0) == 0x80) --keep;
      credits += "\n" + std::string(line.substr(0, keep));
      if (keep < line.size()) credits += "…";
    }
    if (end == text.npos) break;
    text.remove_prefix(end + 1);
  }
  return credits;
}

} // namespace Listi
