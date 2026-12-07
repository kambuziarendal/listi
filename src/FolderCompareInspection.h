// SPDX-License-Identifier: MIT
#pragma once
#include "VirtualFile.h"
#include <array>

namespace Listi {
struct CompareResult;
enum class CompareInspection { Text, Bytes };
struct SelectedInspectionFile {
  std::string path;
  int64_t device, node, size;
  timespec modified, changed;
};
using SelectedInspectionPair = std::array<SelectedInspectionFile, 2>;
bool CanInspectComparedPair(const CompareResult &, size_t index);
std::string InspectComparedPair(const CompareResult &, size_t index, CompareInspection,
                               const TransferControl & = {});
std::string InspectSelectedPair(const SelectedInspectionPair &, CompareInspection,
                               const TransferControl & = {});
}
