// SPDX-License-Identifier: MIT
#include "TextEncoding.h"
#include <algorithm>
#include <array>
#include <cstdint>
#include <stdexcept>
#include <string>

namespace Listi {
namespace {
// Unicode assignments for Windows-1252 bytes 80..9F. Zero marks an undefined byte.
constexpr std::array<uint16_t, 32> high = {
    0x20ac,0,0x201a,0x0192,0x201e,0x2026,0x2020,0x2021,0x02c6,0x2030,0x0160,0x2039,0x0152,0,0x017d,0,
    0,0x2018,0x2019,0x201c,0x201d,0x2022,0x2013,0x2014,0x02dc,0x2122,0x0161,0x203a,0x0153,0,0x017e,0x0178};

bool IsUtf16(TextEncoding encoding) {
  return encoding == TextEncoding::Utf16LE || encoding == TextEncoding::Utf16BE;
}

int ReadByte(FILE *input) {
  const int byte = getc(input);
  if (byte == EOF && ferror(input))
    throw std::runtime_error("Could not read the whole source file.");
  return byte;
}

uint32_t ReadUtf16Unit(FILE *in, int first, bool littleEndian) {
  const int second = ReadByte(in);
  if (first == EOF || second == EOF)
    throw std::runtime_error("Incomplete UTF-16 input.");
  return littleEndian ? (second << 8) | first : (first << 8) | second;
}

uint32_t DecodeUtf16(FILE *in, int first, bool littleEndian) {
  const uint32_t unit = ReadUtf16Unit(in, first, littleEndian);
  if (unit < 0xd800 || unit > 0xdfff) return unit;
  if (unit >= 0xdc00) throw std::runtime_error("Unexpected UTF-16 low surrogate.");
  const uint32_t low = ReadUtf16Unit(in, ReadByte(in), littleEndian);
  if (low < 0xdc00 || low > 0xdfff)
    throw std::runtime_error("Invalid UTF-16 surrogate pair.");
  return 0x10000 + ((unit - 0xd800) << 10) + (low - 0xdc00);
}

uint32_t WindowsCodePoint(unsigned char c) {
  if (c < 0x80 || c >= 0xa0) return c;
  if (high[c - 0x80]) return high[c - 0x80];
  throw std::runtime_error("Undefined Windows-1252 input byte.");
}

uint32_t Decode(FILE *in, int first, TextEncoding encoding) {
  if (IsUtf16(encoding))
    return DecodeUtf16(in, first, encoding == TextEncoding::Utf16LE);
  if (first < 0x80) return first;
  if (encoding == TextEncoding::Windows1252) return WindowsCodePoint(first);
  if (first < 0xc2 || first > 0xf4) throw std::runtime_error("Invalid UTF-8 input.");
  const int count = first < 0xe0 ? 1 : first < 0xf0 ? 2 : 3;
  uint32_t cp = first & (0x7f >> (count + 1));
  for (int i = 0; i < count; ++i) {
    int next = ReadByte(in);
    if (next < 0x80 || next > 0xbf) throw std::runtime_error("Invalid or incomplete UTF-8 input.");
    cp = (cp << 6) | (next & 63);
  }
  if ((count == 2 && cp < 0x800) || (count == 3 && cp < 0x10000) ||
      (cp >= 0xd800 && cp <= 0xdfff) || cp > 0x10ffff) throw std::runtime_error("Invalid UTF-8 input.");
  return cp;
}

void AppendUtf16Unit(std::string &out, uint32_t unit, bool littleEndian) {
  const char low = char(unit & 0xff), highByte = char(unit >> 8);
  out += littleEndian ? low : highByte;
  out += littleEndian ? highByte : low;
}

void Encode(std::string &out, uint32_t cp, TextEncoding encoding) {
  if (IsUtf16(encoding)) {
    const bool littleEndian = encoding == TextEncoding::Utf16LE;
    if (cp > 0xffff) {
      cp -= 0x10000;
      AppendUtf16Unit(out, 0xd800 + (cp >> 10), littleEndian);
      cp = 0xdc00 + (cp & 0x3ff);
    }
    AppendUtf16Unit(out, cp, littleEndian);
  } else if (cp < 0x80) {
    out += char(cp);
  } else if (encoding == TextEncoding::Windows1252) {
    if (cp >= 0xa0 && cp <= 0xff) {
      out += char(cp);
    } else {
      const auto found = std::find(high.begin(), high.end(), cp);
      if (found == high.end()) {
        char codePoint[9]; // U+ followed by up to six hexadecimal digits.
        std::snprintf(codePoint, sizeof(codePoint), "U+%04X", static_cast<unsigned>(cp));
        throw std::runtime_error(std::string(codePoint) + " cannot be represented in Windows-1252.");
      }
      out += char(0x80 + (found - high.begin()));
    }
  } else {
    const unsigned tails = cp < 0x800 ? 1 : cp < 0x10000 ? 2 : 3;
    out += char((tails == 1 ? 0xc0 : tails == 2 ? 0xe0 : 0xf0) | (cp >> (6 * tails)));
    for (unsigned shift = tails; shift; --shift)
      out += char(0x80 | ((cp >> (6 * (shift - 1))) & 63));
  }
}
}

std::string Windows1252ToUtf8(std::string_view bytes) {
  std::string result;
  for (unsigned char c : bytes)
    Encode(result, WindowsCodePoint(c), TextEncoding::Utf8);
  return result;
}

void TranscodeText(FILE *input, TextFormat format, const std::function<void(std::string_view)> &write) {
  std::string out;
  out.reserve(32772);
  const bool utf16Source = IsUtf16(format.source);
  if (IsUtf16(format.destination)) Encode(out, 0xfeff, format.destination);
  bool previousCR = false, first = true;
  for (int byte; (byte = ReadByte(input)) != EOF;) {
    const uint32_t cp = Decode(input, byte, format.source);
    if (first) {
      first = false;
      if (utf16Source && cp == 0xfffe)
        throw std::runtime_error("UTF-16 byte-order mark does not match the selected source encoding.");
      // UTF-16 output already has its own signature; existing UTF-8 to UTF-8
      // conversions keep their UTF-8 signature.
      if (cp == 0xfeff &&
          (utf16Source || (format.source == TextEncoding::Utf8 && format.destination != TextEncoding::Utf8)))
        continue;
    }
    if (cp == 0) throw std::runtime_error("NUL character: input is not supported plain text.");
    if (cp == '\n' && previousCR) {
      previousCR = false;
      continue;
    }
    previousCR = cp == '\r';
    if (previousCR || cp == '\n') {
      if (format.crlf) Encode(out, '\r', format.destination);
      Encode(out, '\n', format.destination);
    } else {
      Encode(out, cp, format.destination);
    }
    if (out.size() >= 32768) {
      write(out);
      out.clear();
    }
  }
  if (!out.empty()) write(out);
}
}
