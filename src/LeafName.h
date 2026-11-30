// SPDX-License-Identifier: MIT
#pragma once
#include <StorageDefs.h>
#include "Utf8Prefix.h"
#include <stdexcept>
#include <string>

namespace Listi {
// Reserve room for a generated suffix without splitting a UTF-8 character.
inline std::string SuffixedLeafName(const std::string &stem,
                                    const std::string &suffix,
                                    size_t limit = B_FILE_NAME_LENGTH - 1) {
  if (suffix.size() > limit)
    throw std::length_error("The filename suffix is too long.");
  return stem.substr(0, Utf8PrefixBytes(stem, limit - suffix.size())) + suffix;
}
}
