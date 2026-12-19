// SPDX-License-Identifier: MIT
#pragma once
#include <charconv>
#include <cstring>
#include <string>
#include <string_view>

namespace Listi::DocumentRenderResult {
inline int PdfLastPage(int requested, const char *bytes, size_t size) {
  const std::string prefix = "Wrong page range given: the first page (" +
      std::to_string(requested) + ") can not be after the last page (";
  if (size <= prefix.size() || memcmp(bytes, prefix.data(), prefix.size()) != 0)
    return 0;
  int last = 0;
  const auto parsed = std::from_chars(bytes + prefix.size(), bytes + size, last);
  return parsed.ec == std::errc{} && std::string_view(parsed.ptr, bytes + size - parsed.ptr) == ").\n" &&
         last > 0 && last < requested ? last : 0;
}
inline int EpubPage(std::string_view leaf) {
  if (leaf.size() <= 8 || leaf.compare(0,4,"page") || leaf.compare(leaf.size()-4,4,".png")) return 0;
  int number = 0;
  const auto end = leaf.data() + leaf.size()-4;
  const auto parsed = std::from_chars(leaf.data()+4,end,number);
  return parsed.ec == std::errc{} && parsed.ptr == end && number > 0 ? number : 0;
}
} // namespace Listi::DocumentRenderResult
