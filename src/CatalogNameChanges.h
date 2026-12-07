// SPDX-License-Identifier: MIT
#pragma once
#include "DisplayPathBytes.h"
#include <set>
#include <string_view>
#include <vector>

namespace Listi {
inline std::string CatalogNameChanges(const std::vector<std::string>& before,
                                      const std::vector<std::string>& after) {
  using Names = std::set<std::string_view>;
  const Names previous(before.begin(), before.end()), current(after.begin(), after.end());
  auto difference = [](const Names& from, const Names& other, const char* label) {
    size_t count = 0;
    std::string examples;
    for (auto path : from) {
      if (other.count(path)) continue;
      if (++count <= 5) examples += "\n  " + DisplayPathBytes(std::string(path));
    }
    return std::string(label) + std::to_string(count) + examples +
           (count > 5 ? "\n  …" : "");
  };
  return difference(current, previous, "Newly recorded: ") + "\n" +
         difference(previous, current, "No longer recorded: ") +
         "\nCompared relative paths only, not file contents or identities.";
}
}
