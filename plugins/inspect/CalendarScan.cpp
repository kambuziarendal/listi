// SPDX-License-Identifier: MIT
#include "PluginApi.h"
#include <cstdio>
#include <cstring>
#include <filesystem>

#ifndef LISTI_PLUGIN_BUILD_API_VERSION
#define LISTI_PLUGIN_BUILD_API_VERSION LISTI_PLUGIN_API_VERSION
#endif

namespace {
ListiResult Scan(const ListiCalendarHostV1 *host, const char *folder, int recursive,
                 char *notice, size_t noticeSize) {
  namespace fs = std::filesystem;
  try {
    const fs::path root(folder);
    const auto scan = [&](auto entries) {
      for (const auto &entry : entries) {
        if (!host->proceed(host->context))
          return kListiStopped;
        if (!fs::is_regular_file(entry.symlink_status()))
          continue;
        char date[32] = {};
        const auto path = entry.path().string();
        const int result = host->probe(host->context, path.c_str(), date, sizeof(date));
        if (result < 0)
          snprintf(notice, noticeSize, "%s", "Some files could not be read.");
        if (result > 0 && !host->entry(host->context,
                                      entry.path().lexically_relative(root).string().c_str(), date))
          return kListiStopped;
      }
      return kListiOk;
    };
    return recursive ? scan(fs::recursive_directory_iterator(root))
                     : scan(fs::directory_iterator(root));
  } catch (const fs::filesystem_error &error) {
    snprintf(notice, noticeSize, "%s",
             recursive ? "Scan incomplete: could not read all folders." : error.what());
  } catch (const std::exception &error) {
    snprintf(notice, noticeSize, "%s", error.what());
  } catch (...) {
    snprintf(notice, noticeSize, "%s", "Photo calendar scan failed.");
  }
  return kListiFailed;
}
int GroupKey(const char *date, size_t prefix, char *output, size_t capacity) {
  if (!date || !output || (prefix != 4 && prefix != 7 && prefix != 10))
    return 0;
  const bool unknown = !*date;
  const char *key = unknown ? "Unknown" : date;
  const size_t length = std::strlen(key);
  const size_t count = !unknown && length > prefix ? prefix : length;
  if (count >= capacity)
    return 0;
  std::memcpy(output, key, count);
  output[count] = 0;
  return 1;
}
} // namespace

extern "C" __attribute__((visibility("default"))) const ListiCalendarPluginV1 listi_calendar_plugin_v1 = {
    LISTI_PLUGIN_MAGIC, LISTI_PLUGIN_BUILD_API_VERSION, "listi_inspect", Scan};

extern "C" __attribute__((visibility("default")))
const ListiCalendarGroupPluginV1 listi_calendar_group_plugin_v1 = {
    LISTI_PLUGIN_MAGIC, LISTI_PLUGIN_BUILD_API_VERSION, "listi_inspect", GroupKey};
