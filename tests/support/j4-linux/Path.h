// SPDX-License-Identifier: MIT
#pragma once

// The test always supplies an explicit private inventory.
struct BPath {
  const char *Path() const { return ""; }
  int Append(const char *) { return -1; }
};
