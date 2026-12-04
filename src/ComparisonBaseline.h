// SPDX-License-Identifier: MIT
#pragma once
#include "FolderCompare.h"

namespace Listi {
struct ComparisonHistory {
  std::string summary;
  // Indexed like CompareResult::entries; labels have static storage.
  std::vector<const char *> labels;
};
bool BaselineEligible(const CompareResult &result);
// Also marks known missing counterparts for review instead of copying them back.
ComparisonHistory ReviewComparisonBaseline(CompareResult &result);
void SaveComparisonBaseline(const CompareResult &result);
}
