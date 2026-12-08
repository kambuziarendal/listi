// SPDX-License-Identifier: MIT
#pragma once
#include <functional>
#include <string>
#include <sys/types.h>

namespace Listi {
struct SlideExcerpt {
  int count = 0;
  std::string text;
  bool truncated = false;
};

// Read one 1-based slide from the selected, pinned file.
SlideExcerpt ReadPptxSlide(int fd, off_t size, int page, const std::function<bool()> &proceed);
}
