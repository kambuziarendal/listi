// SPDX-License-Identifier: MIT
#pragma once
#include "DisplayPathBytes.h"
#include "FileSearch.h"
#include <vector>
#include <string_view>

namespace Listi {
enum class PathListFormat { Nul, Lines };
struct PathListResult {
  std::vector<SearchHit> hits;
  std::vector<std::string> problems;
  std::string incomplete;
};
inline constexpr size_t MaxPastedPathBytes = 1024 * 1024;
PathListResult ResolvePastedPaths(std::string_view text, const std::string &folder,
                                  const std::function<bool()> &cancelled, PathListFormat format = PathListFormat::Lines);
PathListResult ReadPathList(const SearchHit &list, const std::string &folder,
                            PathListFormat format, const std::function<bool()> &cancelled);
}
