// SPDX-License-Identifier: MIT
#pragma once
#include "FolderCompare.h"

namespace Listi {
CompareCriteria LoadComparisonProfile(const std::string &file);
void SaveComparisonProfile(const std::string &file, const CompareCriteria &criteria);
}
