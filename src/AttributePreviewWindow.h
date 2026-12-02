// SPDX-License-Identifier: MIT
#pragma once
#include "FileSearch.h"
#include <vector>

namespace Listi {
bool SearchAttributeWriteBusy();
void OpenAttributePreview(std::vector<SearchHit> hits);
}
