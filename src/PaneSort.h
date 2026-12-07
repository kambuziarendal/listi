// SPDX-License-Identifier: MIT
#pragma once

// Calculated only for the current listing; never a saved attribute slot.
constexpr int kFolderTotalColumn = 16;

struct PaneSort {
  int column = 0;
  bool ascending = true;

  bool StandardColumn() const { return column >= 0 && column <= 2; }
};
