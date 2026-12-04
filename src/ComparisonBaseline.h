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
// Runs comparison and history together on the worker with one saved baseline.
CompareResult CompareWithBaseline(const CompareRequest &, ComparisonHistory &,
                                  const TransferControl & = {});
void SaveComparisonBaseline(const CompareResult &result);
}
