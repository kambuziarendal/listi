// SPDX-License-Identifier: MIT
#pragma once
#include <cstddef>
#include <functional>
#include <string>
#include <sys/types.h>

namespace Listi {
inline constexpr std::size_t kDocxExcerptKiB = 64;

struct SlideExcerpt {
  int count = 0;
  std::string text;
  bool truncated = false;
};

// DOCX, XLSX and PPTX text through the optional listi_inspect add-on. Each call
// reads the caller's pinned, read-only descriptor, and throws with a message for
// the user when the add-on is missing, rejected or cannot read the file.
std::string OfficeDocxExcerpt(int fd, off_t size, const std::function<bool()> &proceed,
                              bool &truncated);
std::string OfficeXlsxExcerpt(int fd, off_t size, const std::function<bool()> &proceed,
                              bool &truncated);
SlideExcerpt OfficePptxSlide(int fd, off_t size, int page, const std::function<bool()> &proceed);
}
