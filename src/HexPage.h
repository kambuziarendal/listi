// SPDX-License-Identifier: MIT
#pragma once
#include <sys/types.h>
#include <string>

class BPositionIO;
namespace Inspector {
constexpr off_t kHexPageSize = 256;
struct HexPage {
  std::string text;
  off_t length;
  size_t bytes;
};
HexPage ReadHexPage(BPositionIO &input, off_t offset);
}
