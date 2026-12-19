// SPDX-License-Identifier: MIT
#include <cstddef>
#include <strings.h>

namespace ListiMedia {
int CoverPriority(const char *name) {
  const char *names[] = {"cover.jpg", "cover.jpeg", "cover.png", "folder.jpg", "folder.png",
                         "front.jpg", "front.png"};
  for (std::size_t i = 0; i < sizeof(names) / sizeof(*names); ++i)
    if (!strcasecmp(name, names[i])) return int(i);
  return 99;
}
} // namespace ListiMedia
