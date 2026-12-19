// SPDX-License-Identifier: MIT
#pragma once
#include <cstdio>
#include <functional>
#include <string>
#include <string_view>

namespace Listi {
enum class TextEncoding { Windows1252, Utf8, Utf16LE, Utf16BE };
struct TextFormat {
  TextEncoding source, destination;
  bool crlf;
};
std::string Windows1252ToUtf8(std::string_view bytes);
// Convert the complete stream. The caller owns the output until this returns.
void TranscodeText(FILE *input, TextFormat format, const std::function<void(std::string_view)> &write);
}
