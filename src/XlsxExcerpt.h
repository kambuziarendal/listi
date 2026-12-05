// SPDX-License-Identifier: MIT
#pragma once
#include <functional>
#include <string>
#include <sys/types.h>

namespace Listi {
// Reads from the caller's pinned, read-only file descriptor.
std::string ReadXlsxExcerpt(int fd, off_t size, const std::function<bool()> &proceed,
                            bool &truncated);
}
