// SPDX-License-Identifier: MIT
#include "XlsxWorksheet.h"
#include <charconv>

namespace Listi::Xlsx {
using namespace DocumentPackage;

std::vector<std::string> ReadStrings(DynamicLibrary &xml, const std::string &bytes,
                                     const Proceed &proceed) {
  std::vector<std::string> strings;
  ParseXml(xml, bytes, [&](const Elements &p, const char **) {
    Check(proceed());
    if (p.size() == 1) Check(SheetTag(p.front(), "sst"));
    if (PathIs(p, {"sst", "si"})) {
      Check(strings.size() < 65536);
      strings.emplace_back();
    }
  }, [&](const Elements &p, std::string_view value) {
    if (PathIs(p, {"sst", "si", "t"}) || PathIs(p, {"sst", "si", "r", "t"}))
      strings.back().append(value);
  });
  return strings;
}

namespace {
unsigned Number(std::string_view text, unsigned maximum) {
  unsigned value = 0;
  const auto parsed = std::from_chars(text.data(), text.data() + text.size(), value);
  Check(parsed.ec == std::errc() && parsed.ptr == text.data() + text.size() && value <= maximum);
  return value;
}

constexpr unsigned maxRow = 1048576, maxColumn = 16384;
unsigned ColumnOf(std::string_view address, unsigned row) {
  size_t digits = address.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZ");
  Check(digits >= 1 && digits <= 3 && Number(address.substr(digits), maxRow) == row);
  unsigned col = 0;
  for (char c : address.substr(0, digits)) col = col * 26 + (c - 'A' + 1);
  Check(col <= maxColumn);
  return col;
}
std::string Address(unsigned column, unsigned row) {
  std::string letters;
  while (column) {
    --column;
    letters.insert(letters.begin(), char('A' + column % 26));
    column /= 26;
  }
  return letters + std::to_string(row);
}

// Limit an individual cell without cutting a UTF-8 character. Other sheets and
// rows still get their own excerpt even if the first cell contains a long note.
void AppendValue(std::string &out, std::string_view value, bool &limited) {
  constexpr size_t maxCellBytes = 192;
  if (value.size() <= maxCellBytes) {
    out.append(value);
    return;
  }
  size_t end = maxCellBytes;
  while (end && (static_cast<unsigned char>(value[end]) & 0xc0) == 0x80) --end;
  out.append(value.substr(0, end));
  out += "…";
  limited = true;
}
}

std::string ReadRows(DynamicLibrary &xml, const std::string &bytes, const Proceed &proceed,
                     const std::vector<std::string> &strings, bool &limited) {
  constexpr unsigned rowLimit = 8, cellLimit = 6;
  unsigned row = 0, col = 0, rowsShown = 0, cellsInRow = 0;
  bool inData = false, sawData = false, formula = false;
  std::string type, value, result;
  ParseXml(xml, bytes, [&](const Elements &p, const char **attrs) {
    Check(proceed());
    if (p.size() == 1) Check(SheetTag(p.front(), "worksheet"));
    if (PathIs(p, {"worksheet", "sheetData"})) {
      Check(!sawData);
      inData = sawData = true;
    } else if (PathIs(p, {"worksheet", "sheetData", "row"})) {
      const auto position = Attr(attrs, "r");
      const auto next = position.empty() ? row + 1 : Number(position, maxRow);
      Check(next > row && next <= maxRow);
      row = next;
      col = cellsInRow = 0;
    } else if (PathIs(p, {"worksheet", "sheetData", "row", "c"})) {
      const auto address = Attr(attrs, "r");
      const auto next = address.empty() ? col + 1 : ColumnOf(address, row);
      Check(next > col && next <= maxColumn);
      col = next;
      type = Attr(attrs, "t");
      value.clear();
      formula = false;
    } else if (PathIs(p, {"worksheet", "sheetData", "row", "c", "f"})) {
      formula = true;
    }
  }, [&](const Elements &p, std::string_view part) {
    if (!inData) return;
    if (type == "inlineStr") {
      if (PathIs(p, {"worksheet", "sheetData", "row", "c", "is", "t"}) ||
          PathIs(p, {"worksheet", "sheetData", "row", "c", "is", "r", "t"})) value.append(part);
    } else if (PathIs(p, {"worksheet", "sheetData", "row", "c", "v"})) {
      value.append(part);
    }
  }, [&](const Elements &p) {
    if (PathIs(p, {"worksheet", "sheetData"})) inData = false;
    if (!PathIs(p, {"worksheet", "sheetData", "row", "c"}) || (value.empty() && !formula)) return;
    std::string_view shown = value;
    if (type == "s" && !value.empty()) {
      const unsigned index = Number(value, 65535);
      Check(index < strings.size());
      shown = strings[index];
    } else if (type == "b" && !value.empty()) {
      Check(value == "0" || value == "1");
      shown = value == "1" ? "TRUE" : "FALSE";
    }
    if (cellsInRow++ == 0) ++rowsShown;
    if (rowsShown > rowLimit || cellsInRow > cellLimit) {
      limited = true;
      return;
    }
    result += cellsInRow == 1 ? "\n" : "   ";
    result += Address(col, row) + ": ";
    if (formula) result += shown.empty() ? "[formula: no stored value]" : "[cached] ";
    AppendValue(result, shown, limited);
  });
  Check(sawData);
  return result;
}
}
