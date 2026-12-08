// SPDX-License-Identifier: MIT
#pragma once
#include <cstdint>
#include <ctime>
#include <stdexcept>
#include <string>
#include <string_view>

namespace Listi {
// An empty result is unavailable, not today's date or the Unix epoch.
inline bool LocalCalendarTime(int64_t seconds, struct tm &local) {
  // Reject timestamps outside the representable calendar range (year 0–9999).
  if (seconds < -62167219200LL || seconds > 253402300799LL)
    return false;
  const time_t value = static_cast<time_t>(seconds);
  return static_cast<int64_t>(value) == seconds && localtime_r(&value, &local);
}

inline std::string FormatCalendarDate(const struct tm &local) {
  char text[32];
  if (!strftime(text, sizeof(text), "%Y-%m-%d", &local))
    return {};
  return text;
}

inline std::string LocalCalendarDate(int64_t seconds) {
  struct tm local {};
  return LocalCalendarTime(seconds, local) ? FormatCalendarDate(local) : std::string();
}

inline std::string ExpandDateToken(std::string pattern, std::string_view token,
                                   const std::string &date, const char *unavailable) {
  size_t pos = 0;
  while ((pos = pattern.find(token, pos)) != std::string::npos) {
    if (date.empty())
      throw std::runtime_error(unavailable);
    pattern.replace(pos, token.size(), date);
    pos += date.size();
  }
  return pattern;
}
inline std::string ExpandRenameDate(const std::string &pattern, const std::string &date) {
  return ExpandDateToken(pattern, "{mtime}", date, "File modification date unavailable for {mtime}.");
}
inline std::string ExpandCaptureDate(const std::string &pattern, const std::string &date) {
  return ExpandDateToken(pattern, "{exifdate}", date,
      "No valid JPEG EXIF DateTimeOriginal for {exifdate}. Nothing was renamed.");
}
}
