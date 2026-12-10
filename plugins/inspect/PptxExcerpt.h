// SPDX-License-Identifier: MIT
#pragma once
#include "OfficeExcerpt.h"
#include <functional>
#include <string>
#include <sys/types.h>

namespace Listi {
// Read one 1-based slide from the selected, pinned file.
SlideExcerpt ReadPptxSlide(int fd, off_t size, int page, const std::function<bool()> &proceed);
}
