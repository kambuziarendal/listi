// SPDX-License-Identifier: MIT
#pragma once
#include <cstddef>
#include <functional>
#include <string>
#include <sys/types.h>

namespace Listi {
inline constexpr std::size_t kDocxExcerptKiB = 64;

// Reads from the caller's pinned, read-only file descriptor.
std::string ReadDocxExcerpt(int fd, off_t size, const std::function<bool()> &proceed,
                            bool &truncated);
}
