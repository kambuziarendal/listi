// SPDX-License-Identifier: MIT
#pragma once

struct PaneSort {
  int column = 0;
  bool ascending = true;

  bool StandardColumn() const { return column >= 0 && column <= 2; }
};
