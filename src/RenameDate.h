// SPDX-License-Identifier: MIT
#pragma once
#include <cstdint>
#include <ctime>
#include <stdexcept>
#include <string>

namespace Listi {
// An empty result is unavailable, not today's date or the Unix epoch.
inline std::string LocalCalendarDate(int64_t seconds) {
  const time_t value = static_cast<time_t>(seconds);
  struct tm local {};
  char text[32];
  if (static_cast<int64_t>(value) != seconds || !localtime_r(&value, &local) ||
      !strftime(text, sizeof(text), "%Y-%m-%d", &local))
    return {};
  return text;
}

inline std::string ExpandRenameDate(std::string pattern, const std::string &date) {
  constexpr char token[] = "{mtime}";
  size_t pos = 0;
  while ((pos = pattern.find(token, pos)) != std::string::npos) {
    if (date.empty())
      throw std::runtime_error("File modification date unavailable for {mtime}.");
    pattern.replace(pos, sizeof(token) - 1, date);
    pos += date.size();
  }
  return pattern;
}
}
