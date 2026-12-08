// SPDX-License-Identifier: MIT
#pragma once
#include <cstdint>
#include <map>
#include <utility>

// Only directory identities with complete scans appear in this table.
using FolderTotals = std::map<std::pair<int64_t, int64_t>, uint64_t>;
struct FolderTotalsScan;
