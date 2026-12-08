// SPDX-License-Identifier: MIT
#pragma once
#include "DuplicateReview.h"
#include <algorithm>
#include <filesystem>

namespace Listi {
inline std::string FolderPrefix(const std::string &path) {
  return path.back() == '/' ? path : path + "/";
}

inline std::vector<std::string> DistinctReviewRoots(const std::vector<std::string> &paths) {
  if (paths.size() != 2) throw std::runtime_error("Choose exactly two folders.");
  std::vector<std::string> roots;
  for (const auto &path : paths) {
    auto canonical = std::filesystem::canonical(path);
    if (!std::filesystem::is_directory(canonical))
      throw std::runtime_error("Choose two local folders.");
    roots.push_back(canonical.string());
  }
  const auto a = FolderPrefix(roots[0]), b = FolderPrefix(roots[1]);
  if (a.compare(0, b.size(), b) == 0 || b.compare(0, a.size(), a) == 0)
    throw std::runtime_error("Choose separate folders, not one inside the other.");
  return roots;
}

// Input groups have already been verified by the contents scan.
inline void KeepCrossFolderGroups(DuplicateReview &review, const std::vector<std::string> &roots) {
  const auto a = FolderPrefix(roots.at(0)), b = FolderPrefix(roots.at(1));
  auto localOnly = [&](const auto &group) {
    bool first = false, second = false;
    for (const auto &file : group) {
      first |= file.path.compare(0, a.size(), a) == 0;
      second |= file.path.compare(0, b.size(), b) == 0;
      if (first && second) return false;
    }
    return true;
  };
  review.groups.erase(std::remove_if(review.groups.begin(), review.groups.end(), localOnly),
                      review.groups.end());
}
}
