// SPDX-License-Identifier: MIT
#include "PluginApi.h"
#include <strings.h>
#include <string_view>

#ifndef LISTI_PLUGIN_BUILD_API_VERSION
#define LISTI_PLUGIN_BUILD_API_VERSION LISTI_PLUGIN_API_VERSION
#endif

namespace {
int IsSpokenDisc(const char *leaf) {
  if (!leaf) return 0;
  const std::string_view name(leaf);
  for (const std::string_view prefix : {"cd", "disc", "disk"}) {
    if (strncasecmp(leaf, prefix.data(), prefix.size())) continue;
    size_t i = prefix.size();
    while (i < name.size() && (name[i] == ' ' || name[i] == '-')) ++i;
    if (i == name.size()) return 0;
    for (; i < name.size(); ++i)
      if (name[i] < '0' || name[i] > '9') return 0;
    return 1;
  }
  return 0;
}
} // namespace

extern "C" __attribute__((visibility("default"))) const ListiMediaDiscPluginV1 listi_media_disc_plugin_v1 = {
    LISTI_PLUGIN_MAGIC, LISTI_PLUGIN_BUILD_API_VERSION, "listi_media", IsSpokenDisc};
