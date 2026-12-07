// SPDX-License-Identifier: MIT
#pragma once
#include <Message.h>
#include <string>

namespace Listi {
constexpr uint32 kOpenNulPaths = 'stnp';
constexpr uint32 kOpenStdinPaths = 'stip';
// Leave space for the directory and message envelope in the roster request.
constexpr size_t kStdinPathsLimit = 32768;
inline bool ValidStdinPaths(const std::string &text, bool nul) {
  return !text.empty() && text.size() <= kStdinPathsLimit && (nul ? text.back() == '\0' : text.find('\0') == text.npos);
}
}
