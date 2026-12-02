// SPDX-License-Identifier: MIT
#include "HexPage.h"
#include <DataIO.h>
#include <algorithm>
#include <array>
#include <cstdint>
#include <iomanip>
#include <sstream>
#include <stdexcept>

namespace Inspector {
HexPage ReadHexPage(BPositionIO &input, off_t offset) {
  off_t length;
  if (input.GetSize(&length) != B_OK || length < 0)
    throw std::runtime_error("Cannot determine file size.");
  if (offset < 0 || offset % kHexPageSize != 0 ||
      (offset != 0 && offset >= length))
    throw std::runtime_error("Page is outside the file.");

  std::array<unsigned char, kHexPageSize> buffer;
  const size_t bytes = std::min(kHexPageSize, length - offset);
  size_t read = 0;
  while (read < bytes) {
    const ssize_t n = input.ReadAt(offset + read, buffer.data() + read, bytes - read);
    if (n <= 0 || size_t(n) > bytes - read)
      throw std::runtime_error("Could not read this page. The file may have changed.");
    read += n;
  }

  std::ostringstream out;
  out << std::hex << std::uppercase << std::setfill('0');
  for (size_t row = 0; row < bytes; row += 16) {
    if (row != 0)
      out << '\n';
    out << std::setw(16) << uint64_t(offset + row) << "  ";
    const size_t count = std::min<size_t>(16, bytes - row);
    for (size_t col = 0; col < 16; ++col) {
      if (col < count)
        out << std::setw(2) << unsigned(buffer[row + col]) << ' ';
      else
        out << "   ";
    }
    out << " |";
    for (size_t col = 0; col < count; ++col) {
      const auto byte = buffer[row + col];
      out << (byte >= 0x20 && byte <= 0x7e ? char(byte) : '.');
    }
    out << '|';
  }
  return {out.str(), length, bytes};
}
}
