// SPDX-License-Identifier: MIT
#pragma once
#include <algorithm>
#include <string>
#include <string_view>
#include <sstream>

namespace Listi {
inline std::string ByteAt(std::string_view contents, size_t offset) {
  if (offset == contents.size()) return "[end of file]";
  constexpr char digits[] = "0123456789ABCDEF";
  const auto byte = static_cast<unsigned char>(contents[offset]);
  return {'0', 'x', digits[byte >> 4], digits[byte & 0xf]};
}

inline std::string ByteContext(std::string_view bytes, size_t offset) {
  const size_t radius = 4;
  const size_t start = offset > radius ? offset - radius : 0;
  const size_t end = offset + std::min(bytes.size() - offset, radius + 1);
  std::string text = start ? "… " : "";
  for (size_t i = start; i < end; ++i) {
    if (i != start) text += ' ';
    const auto hex = ByteAt(bytes, i).substr(2);
    text += i == offset ? "[" + hex + "]" : hex;
  }
  if (offset == bytes.size()) text += text.empty() ? "[EOF]" : " [EOF]";
  if (end < bytes.size()) text += " …";
  return text;
}

inline std::string InspectBytes(std::string_view left, std::string_view right) {
  const auto [leftByte, rightByte] = std::mismatch(left.begin(), left.end(), right.begin(), right.end());
  if (leftByte == left.end() && rightByte == right.end())
    return "No byte difference. The file contents are identical. Bytes compared per file: " + std::to_string(left.size()) + ".";
  const auto offset = static_cast<size_t>(leftByte - left.begin());
  std::ostringstream hexOffset;
  hexOffset << "0x" << std::hex << std::uppercase << offset;
  return "First byte difference at offset " + std::to_string(offset) + " (zero-based). Hex offset: " + hexOffset.str() + "." +
         "\nLeft: " + ByteAt(left, offset) + "\nRight: " + ByteAt(right, offset) +
         "\nLeft context: " + ByteContext(left, offset) + "\nRight context: " + ByteContext(right, offset);
}
}
