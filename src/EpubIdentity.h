// SPDX-License-Identifier: MIT
#pragma once
#include <string>
#include <sys/stat.h>

namespace Listi {
// Identify a supported, self-contained EPUB by its local ZIP/OCF and reading
// order, not its suffix. Never renders, fetches URLs, or extracts to disk.
bool IsLocalEpub(const std::string &path, const struct stat &expected);
}
