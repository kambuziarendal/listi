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
ComparisonHistory ReviewComparisonBaseline(const CompareResult &result);
void SaveComparisonBaseline(const CompareResult &result);
}
