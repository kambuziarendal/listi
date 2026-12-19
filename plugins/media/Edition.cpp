// SPDX-License-Identifier: MIT
#include "PluginApi.h"
#include <map>
#include <set>
#include <string_view>

namespace ListiMedia {
int CompareEdition(const ListiEditionPositionV1 *edition, size_t count,
                   const ListiEditionPositionV1 *local, size_t localCount,
                   unsigned char *present) {
  try {
    std::map<std::string_view, size_t> entries;
    std::set<std::pair<int, int>> positions;
    for (size_t i = 0; i < count; ++i) {
      const auto &entry = edition[i];
      if (!*entry.id || entry.disc < 1 || entry.position < 1 ||
          !entries.emplace(entry.id, i).second ||
          !positions.emplace(entry.disc, entry.position).second)
        return 1;
      present[i] = 0;
    }
    for (size_t i = 0; i < localCount; ++i) {
      const auto &entry = local[i];
      const auto found = entries.find(entry.id);
      if (found == entries.end() || edition[found->second].disc != entry.disc ||
          edition[found->second].position != entry.position || present[found->second])
        return 2;
      present[found->second] = 1;
    }
    return 0;
  } catch (...) {
    return -1;
  }
}
} // namespace ListiMedia
