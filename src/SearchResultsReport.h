// SPDX-License-Identifier: MIT
#pragma once
#include "VirtualFile.h"
#include <functional>
#include <map>
#include <string_view>
#include <stdexcept>

namespace Listi {
inline std::string BuildSearchResultsReport(
    const std::string &root, const std::string &status, size_t rowCount,
    const std::function<const std::string &(size_t)> &pathAt, size_t byteLimit,
    const std::string &secondRoot = {}, bool byFolder = false) {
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
  append("\nDisplayed results: " + std::to_string(rowCount));
  if (!byFolder) {
    append("\n\nPaths (one percent-encoded absolute path per line):\n");
    for (size_t i = 0; i < rowCount; ++i)
      append(EncodePath(pathAt(i)) + "\n");
  } else {
    append("\n\nMatching entries by folder (percent-encoded names):\n");
    // References point into the displayed rows, unchanged during this call.
    std::map<std::string_view, std::vector<std::string_view>> folders;
    for (size_t i = 0; i < rowCount; ++i) {
      std::string_view path(pathAt(i));
      const size_t leaf = path.rfind('/') + 1;
      folders[path.substr(0, leaf)].push_back(path.substr(leaf));
    }
    for (const auto &folder : folders) {
      append(EncodePath(std::string(folder.first)) + "\n");
      for (auto name : folder.second)
        append("  " + EncodePath(std::string(name)) + "\n");
    }
  }
  return report;
}
} // namespace Listi
