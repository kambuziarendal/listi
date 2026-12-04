// SPDX-License-Identifier: MIT
#pragma once
#include "VirtualFile.h"
#include <functional>
#include <stdexcept>

namespace Listi {
inline std::string BuildSearchResultsReport(
    const std::string &root, const std::string &status, size_t rowCount,
    const std::function<const std::string &(size_t)> &pathAt, size_t byteLimit,
    const std::string &secondRoot = {}) {
  std::string report;
  const auto append = [&](const std::string &text) {
    if (text.size() > byteLimit - report.size())
      throw std::runtime_error("The results report exceeds the clipboard text limit. Narrow the search and try again.");
    report += text;
  };
  append("Listi Find files report\nRequested folder: " + EncodePath(root) + "\n");
  if (!secondRoot.empty())
    append("Requested second folder: " + EncodePath(secondRoot) + "\n");
  append("Status: ");
  // Status can quote an inaccessible filename or a system error. Keep it
  // one line and readable even if the source contains non-text bytes.
  std::string readableStatus;
  for (unsigned char byte : status)
    if (byte >= 0x20 && byte < 0x7f)
      readableStatus += char(byte);
    else
      readableStatus += EncodePath(std::string(1, char(byte)));
  append(readableStatus);
  append("\nDisplayed results: " + std::to_string(rowCount) +
         "\n\nPaths (one percent-encoded absolute path per line):\n");
  for (size_t i = 0; i < rowCount; ++i)
    append(EncodePath(pathAt(i)) + "\n");
  return report;
}
} // namespace Listi
