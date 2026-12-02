// SPDX-License-Identifier: MIT
// Host or Haiku: c++ -std=c++17 -Isrc tests/board-status-names.cpp && ./a.out
#include "BoardStatus.h"
#include <cassert>

int main() {
  using Listi::NamedBoardLane;
  assert(NamedBoardLane("Draft") == 0);
  assert(NamedBoardLane("In review") == 1);
  assert(NamedBoardLane("Done") == 2);
  assert(NamedBoardLane("") == -1);
  assert(NamedBoardLane("done") == -1);
  assert(NamedBoardLane("Done ") == -1);
  assert(NamedBoardLane(std::string_view("Done\0x", 6)) == -1);
}
