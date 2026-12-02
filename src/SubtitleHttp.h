// SPDX-License-Identifier: MIT
#pragma once
#include <cstddef>
#include <string>

namespace Listi {
std::string SubtitleEncode(const std::string& value);
std::string SubtitleGet(const std::string& url, size_t limit, size_t timeoutSeconds = 15);
}
