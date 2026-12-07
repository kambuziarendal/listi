// SPDX-License-Identifier: MIT
#pragma once
#include <iosfwd>

namespace Listi {
enum class TableDirection { CsvToTsv, TsvToCsv };
// Throws on invalid syntax or I/O failure. Output must be unpublished scratch.
void ConvertTable(std::istream& input, std::ostream& output, TableDirection direction);
}
