// SPDX-License-Identifier: MIT
#pragma once
#include "FolderCompare.h"

namespace Listi {
enum class CompareInspection { Text, Bytes };
bool CanInspectComparedPair(const CompareResult &, size_t index);
std::string InspectComparedPair(const CompareResult &, size_t index, CompareInspection,
                               const TransferControl & = {});
}
