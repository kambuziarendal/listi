// SPDX-License-Identifier: MIT
#pragma once
#include "FileSearch.h"
#include <vector>

namespace Listi {
struct PathListResult {
  std::vector<SearchHit> hits;
  std::vector<std::string> problems;
  std::string incomplete;
};
PathListResult ReadPathList(const SearchHit &list, const std::string &folder,
                            const std::function<bool()> &cancelled);
std::string DisplayPathBytes(const std::string &path);
}
