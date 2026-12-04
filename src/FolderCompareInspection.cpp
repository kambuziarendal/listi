// SPDX-License-Identifier: MIT
#include "FolderCompareInspection.h"
#include "DisplayPathBytes.h"
#include "PlainUtf8.h"
#include "UnavailableVolume.h"
#include "Utf8Prefix.h"
#include <algorithm>
#include <unistd.h>

namespace Listi {
bool CanInspectComparedPair(const CompareResult &result, size_t index) {
  return result.complete && !result.projectCopies && result.planScope == ComparePlanScope::Local &&
         index < result.entries.size() && bool(result.entries[index].inspectionPair);
}

namespace {
constexpr off_t kInspectionFileLimit = 256 * 1024;
constexpr size_t kLinePreviewBytes = 180;

void Need(bool ok, const std::string &message) {
  if (!ok) throw std::runtime_error(message);
}

std::string_view NextTextLine(std::string_view &remaining) {
  const auto newline = remaining.find('\n');
  auto line = remaining.substr(0, newline == remaining.npos ? remaining.size() : newline + 1);
  remaining.remove_prefix(line.size());
  return line;
}

std::string TextLinePreview(std::string_view line) {
  if (line.empty()) return "[end of file]";
  const bool terminated = line.back() == '\n';
  if (terminated) line.remove_suffix(1);
  const auto keep = Utf8PrefixBytes(line, kLinePreviewBytes);
  auto text = "\"" + DisplayPathBytes(std::string(line.substr(0, keep))) + "\"";
  if (keep < line.size()) text += " [line preview truncated]";
  if (!terminated) text += " [no final newline]";
  return text;
}
std::string InspectText(std::string_view left, std::string_view right, const TransferControl &control) {
  if (!ValidPlainUtf8(left) || !ValidPlainUtf8(right))
    return "Text inspection requires plain UTF-8. Use Inspect first byte difference for raw bytes.";
  if (left == right)
    return "No text difference. The file contents are identical.";
  std::string_view previous;
  auto leftLine = NextTextLine(left), rightLine = NextTextLine(right);
  size_t line = 1;
  while (leftLine == rightLine) {
    control.Check();
    previous = leftLine;
    leftLine = NextTextLine(left);
    rightLine = NextTextLine(right);
    ++line;
  }
  auto inspection = "First text difference at line " + std::to_string(line) + ".";
  if (line > 1) inspection += "\nPrevious shared line: " + TextLinePreview(previous);
  inspection += "\nLeft: " + TextLinePreview(leftLine) + "\nRight: " + TextLinePreview(rightLine);
  if (!left.empty()) inspection += "\nNext on left: " + TextLinePreview(NextTextLine(left));
  if (!right.empty()) inspection += "\nNext on right: " + TextLinePreview(NextTextLine(right));
  return inspection;
}

std::string ByteAt(std::string_view contents, size_t offset) {
  if (offset == contents.size()) return "[end of file]";
  constexpr char digits[] = "0123456789ABCDEF";
  const auto byte = static_cast<unsigned char>(contents[offset]);
  return {'0', 'x', digits[byte >> 4], digits[byte & 0xf]};
}

std::string InspectBytes(std::string_view left, std::string_view right) {
  const auto [leftByte, rightByte] = std::mismatch(left.begin(), left.end(), right.begin(), right.end());
  if (leftByte == left.end() && rightByte == right.end())
    return "No byte difference. The file contents are identical.";
  const auto offset = static_cast<size_t>(leftByte - left.begin());
  return "First byte difference at offset " + std::to_string(offset) + " (zero-based)." +
         "\nLeft: " + ByteAt(left, offset) + "\nRight: " + ByteAt(right, offset);
}
}

std::string InspectComparedPair(const CompareResult &result, size_t index, CompareInspection mode,
                               const TransferControl &control) {
  if (!CanInspectComparedPair(result, index))
    return "Select a regular file present in both folders after a complete local comparison.";
  const auto &entry = result.entries[index];
  const auto &pair = *entry.inspectionPair;
  const auto verifyRoot = [](const ComparedFolder &root) {
    struct stat current;
    const char *error = "A compared folder changed. Run the comparison again.";
    Need(!InterruptedVolumes().ContainsResolved(root.path) && !lstat(root.path.c_str(), &current) &&
         S_ISDIR(current.st_mode) && current.st_dev == root.device && current.st_ino == root.node, error);
#ifdef __HAIKU__
    Need(current.st_crtim.tv_sec == root.created.tv_sec &&
         current.st_crtim.tv_nsec == root.created.tv_nsec, error);
#endif
  };
  const auto verifyFile = [&](const std::string &path, const struct stat &revision) {
    control.Check();
    struct stat current;
    Need(!InterruptedVolumes().ContainsResolved(path) && !lstat(path.c_str(), &current) &&
         SameLocalRevision(revision, current),
         "File changed or is unavailable: " + DisplayPathBytes(path) + ". Run the comparison again.");
  };
  try {
    control.Check();
    verifyRoot(result.leftFolder);
    verifyRoot(result.rightFolder);
    verifyFile(entry.left, pair.leftRevision);
    verifyFile(entry.right, pair.rightRevision);
    if (pair.leftRevision.st_size > kInspectionFileLimit || pair.rightRevision.st_size > kInspectionFileLimit)
      return "File inspection is limited to 256 KiB per file. No file contents were read.";
    const auto read = [&](const std::string &path, const struct stat &revision) {
      std::string bytes;
      ReadLocalPrefix(path, revision, static_cast<size_t>(revision.st_size),
                      [&](const char *data, size_t size) { bytes.append(data, size); }, control);
      return bytes;
    };
    const auto left = read(entry.left, pair.leftRevision);
    const auto right = read(entry.right, pair.rightRevision);
    const auto inspection = mode == CompareInspection::Bytes ? InspectBytes(left, right)
                                                            : InspectText(left, right, control);
    verifyRoot(result.leftFolder);
    verifyRoot(result.rightFolder);
    verifyFile(entry.left, pair.leftRevision);
    verifyFile(entry.right, pair.rightRevision);
    return inspection;
  } catch (const Cancelled &) {
    return "File inspection cancelled.";
  } catch (const std::exception &error) {
    return std::string("File inspection unavailable: ") + error.what();
  }
}
} // namespace Listi
