// SPDX-License-Identifier: MIT
#pragma once
#include <String.h>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <stdexcept>

extern "C" BString __real__Z12SettingsPathPKc(const char *);

// GUI tests create copy jobs and comparison baselines. Keep their paths out
// of the developer's saved history; leave unrelated settings routing alone.
inline BString AuditSettingsPath(const char *name) {
  constexpr char pairPrefix[] = "Listi_compare_baseline_";
  if (strcmp(name, "Listi_copy_reports") != 0 && strcmp(name, "Listi_copy_timings") != 0 &&
      strcmp(name, "Listi_compare_baseline") != 0 &&
      strncmp(name, pairPrefix, sizeof(pairPrefix) - 1) != 0)
    return __real__Z12SettingsPathPKc(name);
  struct TempDirectory {
    std::filesystem::path path;
    TempDirectory() {
      char scratch[] = "/tmp/listi-audit-copy-reports-XXXXXX";
      if (!mkdtemp(scratch)) throw std::runtime_error("Cannot isolate copy history");
      path = std::filesystem::canonical(scratch);
    }
    ~TempDirectory() {
      std::error_code ignored;
      std::filesystem::remove_all(path, ignored);
    }
  };
  static const TempDirectory temp;
  return (temp.path / name).c_str();
}
