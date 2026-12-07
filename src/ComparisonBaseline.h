// SPDX-License-Identifier: MIT
#pragma once
#include "FolderCompare.h"

namespace Listi {
struct ComparisonHistory {
  std::string summary;
  // Indexed like CompareResult::entries; labels have static storage.
  std::vector<const char *> labels;
  std::vector<size_t> conflicts; // Original result indices in display order.
  bool hasBaseline = false;
  std::string version; // Exact persisted snapshot used to classify these rows.
  std::vector<size_t> updateRows; // One-sided changes in the selected copy direction.
};
CompareRows SelectComparisonRows(const CompareResult &, const ComparisonHistory &,
                                 bool showMatches, bool conflictsOnly, size_t limit);
bool BaselineEligible(const CompareResult &result);
// Runs comparison and history together on the worker with one saved baseline.
CompareResult CompareWithBaseline(const CompareRequest &, ComparisonHistory &,
                                  const TransferControl & = {});
std::string SaveComparisonBaseline(const CompareResult &result, std::string_view expectedVersion = {});
// Files are updated only by the explicitly approved callback. It must throw on
// partial or uncertain delivery. Only a successful row advances the baseline.
std::string ApplyComparisonUpdate(const CompareResult &, size_t, std::string_view expectedVersion,
                                  const std::function<std::string()> &update);
}
