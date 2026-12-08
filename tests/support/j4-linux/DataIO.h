// SPDX-License-Identifier: MIT
#pragma once
#include <cstddef>
struct BMemoryIO {
  BMemoryIO(const void *data, size_t size) : data(data), size(size) {}
  const void *data;
  size_t size;
};
