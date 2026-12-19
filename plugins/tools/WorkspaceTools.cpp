// SPDX-License-Identifier: MIT
#include "BoardStatus.h"
#include <algorithm>
#include <cstring>

namespace ListiTools {
int BoardLane(const char *value, size_t size, int exists, int editableString) {
  if (!exists) return 0;
  return editableString ? Listi::NamedBoardLane({value, size}) : -1;
}

int QueueWindows(int count, int *queued, void *context, int (*open)(void *, int)) {
  if (count <= 0 || *queued < 0 || *queued > count) return 0;
  while (*queued < count) {
    if (!open(context, *queued)) return 0;
    ++*queued;
  }
  return 1;
}

int ProfileName(const char *raw, size_t size, char *out, size_t capacity) {
  std::string_view name(raw, size);
  const auto first = name.find_first_not_of(" \t\r\n");
  if (first == name.npos) return 0;
  name = name.substr(first, name.find_last_not_of(" \t\r\n") - first + 1);
  if (name.size() > 80 || name.size() >= capacity ||
      std::any_of(name.begin(), name.end(), [](unsigned char c) { return c < 32 || c == 127; }))
    return 0;
  memcpy(out, name.data(), name.size());
  out[name.size()] = 0;
  return 1;
}
} // namespace ListiTools
