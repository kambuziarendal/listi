// SPDX-License-Identifier: MIT
#pragma once
#include <cstdint>
#include <string>
#include <sys/stat.h>
class BMessage;
namespace Listi {
// Keep the user's calendar dates, not resolved timestamps, in saved criteria.
struct SearchFilters {
  std::string extension, minimumSize, maximumSize, fromDate, throughDate;
  bool created = false;
  bool Active() const;
};
struct CompiledSearchFilters {
  std::string extension;
  int64_t minimum = -1, maximum = -1;
  int64_t fromDay = 0, throughDay = 0; // Inclusive YYYYMMDD; zero means unbounded.
  bool active = false, created = false;
  bool Matches(const std::string &path, const struct stat &) const;
};
// Throws on invalid criteria. Compare the file's local calendar day to both bounds.
CompiledSearchFilters CompileSearchFilters(const SearchFilters &);
bool WriteSearchFilters(BMessage &, const SearchFilters &);
SearchFilters ReadSearchFilters(const BMessage &);
}
