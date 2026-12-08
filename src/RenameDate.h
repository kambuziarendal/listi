// SPDX-License-Identifier: MIT
#pragma once
#include <cerrno>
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
  if (static_cast<int64_t>(value) != seconds)
    return false;
  errno = 0;
  if (!localtime_r(&value, &local) || errno == EOVERFLOW)
    return false;
#ifdef __HAIKU__
  // libroot's ICU calendar can silently clamp extreme timestamps. Verify
  // its reported Gregorian day, using the offset for this instant (not
  // mktime, which would have to guess at a repeated local hour).
  const int64_t year = int64_t(local.tm_year) + 1900;
  if (year > 1582) {
    const auto leapYearsThrough = [](int64_t y) { return y / 4 - y / 100 + y / 400; };
    const int64_t calendarDay = 365 * (year - 1970) + leapYearsThrough(year - 1)
        - leapYearsThrough(1969) + local.tm_yday;
    // Split before adding the offset so even INT64_MAX cannot overflow.
    const int64_t wall = seconds % 86400 + local.tm_gmtoff;
    const int64_t actualDay = seconds / 86400 + wall / 86400 - (wall % 86400 < 0);
    if (calendarDay != actualDay)
      return false;
  }
#endif
  return true;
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
