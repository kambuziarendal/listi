// SPDX-License-Identifier: MIT
#include "PluginApi.h"
#include <string_view>

namespace ListiMedia {
int PartBefore(const ListiPlaybackPartV1 *a, const ListiPlaybackPartV1 *b, int podcasts,
               int (*naturalCompare)(ListiMediaBytesV1, ListiMediaBytesV1)) {
  const auto view = [](ListiMediaBytesV1 s) { return std::string_view(s.bytes, s.size); };
  if (podcasts && view(a->date) != view(b->date)) return view(a->date) > view(b->date);
  if (a->disc != b->disc) return a->disc < b->disc;
  if (a->track != b->track) return a->track < b->track;
  if (view(a->path) != view(b->path)) {
    const int diff = naturalCompare(a->path, b->path);
    return diff ? diff < 0 : view(a->path) < view(b->path);
  }
  return a->startMs < b->startMs;
}

size_t QueueStep(size_t current, size_t count, int direction, void *context,
                 int (*sameFile)(void *, size_t)) {
  if (current >= count) return count;
  if (direction < 0) return current ? current - 1 : count;
  if (direction != 1) return count;
  size_t next = current + 1;
  while (next < count && sameFile && sameFile(context, next)) ++next;
  return next;
}
} // namespace ListiMedia
