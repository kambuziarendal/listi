// SPDX-License-Identifier: MIT
#pragma once
#include "ComparisonBaseline.h"
#include <SupportDefs.h>

class BWindow;
namespace Listi {
constexpr uint32 kSyncReviewClosed = 'syrc';
// Returns the review choices to the owning window. Closing without Apply
// sends only the review ID and never starts a transfer.
void ShowFolderSyncReview(BWindow &, const CompareResult &,
                          const std::vector<SyncRow> &, int64 reviewID);
}
