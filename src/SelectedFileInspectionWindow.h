// SPDX-License-Identifier: MIT
#pragma once
#include "FolderCompareInspection.h"
#include <optional>

class Pane;

namespace Listi {
std::optional<SelectedInspectionPair> SelectedPairForInspection(const Pane &);
void OpenSelectedFileInspection(SelectedInspectionPair);
}
