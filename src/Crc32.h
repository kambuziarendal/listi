// SPDX-License-Identifier: MIT
#pragma once
#include <array>
#include <cstddef>
#include <cstdint>

namespace Listi {
// CRC-32/IEEE as used by SFV, ARJ and RAR. Start a stream with zero.
constexpr auto Crc32Table() {
  std::array<uint32_t, 256> table{};
  for (uint32_t index = 0; index < table.size(); ++index) {
    auto value = index;
    for (unsigned bit = 0; bit < 8; ++bit)
      value = (value >> 1) ^ ((value & 1) ? 0xedb88320 : 0);
    table[index] = value;
  }
  return table;
}

inline uint32_t UpdateCrc32(uint32_t crc, const void *data, size_t count) {
  const auto *bytes = static_cast<const unsigned char *>(data);
  static constexpr auto table = Crc32Table();
  crc = ~crc;
  for (size_t i = 0; i < count; ++i)
    crc = table[(crc ^ bytes[i]) & 255] ^ (crc >> 8);
  return ~crc;
}
} // namespace Listi
