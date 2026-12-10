#include "ByteDifference.h"
#include <iterator>
// SPDX-License-Identifier: MIT
#include "FolderCompareInspection.h"
#include "DisplayPathBytes.h"
#include "OdtBodySearch.h"
#include "OfficeExcerpt.h"
#include "FolderCompare.h"
#include "PlainUtf8.h"
#include "UnavailableVolume.h"
#include "Utf8Prefix.h"
#include <algorithm>
#include <fcntl.h>
#include <strings.h>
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
  const auto mismatch = std::mismatch(leftLine.begin(), leftLine.end(), rightLine.begin(), rightLine.end());
  const auto column = std::distance(leftLine.begin(), mismatch.first) + 1;
  inspection += " Byte column " + std::to_string(column) + " (one-based).";
  if (line > 1) inspection += "\nPrevious shared line: " + TextLinePreview(previous);
  inspection += "\nLeft: " + TextLinePreview(leftLine) + "\nRight: " + TextLinePreview(rightLine);
  if (!left.empty()) inspection += "\nNext on left: " + TextLinePreview(NextTextLine(left));
  if (!right.empty()) inspection += "\nNext on right: " + TextLinePreview(NextTextLine(right));
  return inspection;
}

std::string_view DocumentType(const std::string &path) {
  const auto dot = path.rfind('.');
  if (dot != path.npos) {
    if (strcasecmp(path.c_str() + dot, ".odt") == 0) return "ODT";
    if (strcasecmp(path.c_str() + dot, ".docx") == 0) return "DOCX";
  }
  return {};
}

std::string ReadOdtExcerpt(int fd, off_t size, const std::function<bool()> &proceed,
                           bool &clipped) {
  std::string text;
  bool first = true;
  const auto append = [&](std::string_view part) {
    if (clipped) return;
    const auto keep = Utf8PrefixBytes(part, 64 * 1024 - text.size());
    text.append(part.substr(0, keep));
    clipped = keep < part.size();
  };
  const auto result = SearchOdtBody(fd, size, {}, proceed, [&](std::string_view paragraph) {
    if (!first) append("\n");
    first = false;
    append(paragraph);
  });
  if (result == OdtMatch::Cancelled) throw Cancelled{};
  Need(result != OdtMatch::Unreadable, "ODT text excerpt unavailable: cannot read document body.");
  return text;
}

std::string InspectDocument(const std::string &leftPath, const std::string &rightPath,
                            const ComparedFilePair &pair, const TransferControl &control,
                            const std::string &type) {
  const auto read = [&](const std::string &path, const struct stat &expected, bool &clipped) {
    control.Check();
    struct Descriptor {
      int fd;
      ~Descriptor() { if (fd >= 0) close(fd); }
    } file{open(path.c_str(), O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC)};
    struct stat st;
    Need(file.fd >= 0 && !fstat(file.fd, &st) && SameLocalRevision(expected, st),
         "Cannot open the observed " + type + " revision: " + DisplayPathBytes(path));
    const auto proceed = [&] { return !control.proceed || control.proceed(); };
    try {
      if (type == "ODT") return ReadOdtExcerpt(file.fd, st.st_size, proceed, clipped);
      return OfficeDocxExcerpt(file.fd, st.st_size, proceed, clipped);
    } catch (const std::exception &) {
      control.Check();
      throw;
    }
  };
  bool leftClipped = false, rightClipped = false;
  const auto left = read(leftPath, pair.leftRevision, leftClipped);
  const auto right = read(rightPath, pair.rightRevision, rightClipped);
  const auto limit = "Excerpt truncated at the " + std::to_string(kDocxExcerptKiB) + " KiB limit";
  const auto common = std::min(left.size(), right.size());
  if (left.compare(0, common, right, 0, common) == 0) {
    if ((leftClipped && left.size() <= right.size()) ||
        (rightClipped && right.size() <= left.size()))
      return "Observed " + type + " text prefix matches. " + limit + "; remaining text is unknown.";
    if (left == right)
      return "Extracted " + type + " body text matches. This does not establish identical documents.";
  }
  auto report = type + " body-text excerpt (lines, not paragraphs):\n" + InspectText(left, right, control);
  if (leftClipped || rightClipped) report += "\n" + limit + "; context may be incomplete.";
  return report;
}


void VerifyRoot(const ComparedFolder &root) {
  struct stat current;
  const char *error = "A compared folder changed. Run the comparison again.";
  Need(!InterruptedVolumes().ContainsResolved(root.path) && !lstat(root.path.c_str(), &current) &&
       S_ISDIR(current.st_mode) && current.st_dev == root.device && current.st_ino == root.node, error);
#ifdef __HAIKU__
  Need(current.st_crtim.tv_sec == root.created.tv_sec &&
       current.st_crtim.tv_nsec == root.created.tv_nsec, error);
#endif
}

struct stat SnapshotRegularFile(const std::string &path) {
  struct stat current;
  Need(!InterruptedVolumes().ContainsResolved(path) && !lstat(path.c_str(), &current) && S_ISREG(current.st_mode),
       "File is unavailable or no longer regular: " + DisplayPathBytes(path) + ".");
  return current;
}

struct stat SnapshotSelectedFile(const SelectedInspectionFile &entry) {
  Need(!entry.path.empty() && entry.path.front() == '/', "Select two local regular files.");
  const auto current = SnapshotRegularFile(entry.path);
  Need(current.st_dev == entry.device && current.st_ino == entry.node &&
       current.st_size == entry.size && current.st_mtim.tv_sec == entry.modified.tv_sec &&
       current.st_mtim.tv_nsec == entry.modified.tv_nsec && current.st_ctim.tv_sec == entry.changed.tv_sec &&
       current.st_ctim.tv_nsec == entry.changed.tv_nsec,
       "Selection changed: " + DisplayPathBytes(entry.path) + ". Refresh the panel and select both files again.");
  return current;
}

std::string InspectObservedFiles(const std::string &leftPath, const std::string &rightPath,
                                 const ComparedFilePair &pair, CompareInspection mode,
                                 const TransferControl &control, const char *retry) {
  const auto verifyFile = [&](const std::string &path, const struct stat &revision) {
    control.Check();
    const auto current = SnapshotRegularFile(path);
    Need(SameLocalRevision(revision, current), "File changed: " + DisplayPathBytes(path) + ". " + retry);
  };
  verifyFile(leftPath, pair.leftRevision);
  verifyFile(rightPath, pair.rightRevision);
  if (pair.leftRevision.st_size > kInspectionFileLimit || pair.rightRevision.st_size > kInspectionFileLimit)
    return "File inspection is limited to 256 KiB per file. Left: " + std::to_string(pair.leftRevision.st_size)
        + " bytes; right: " + std::to_string(pair.rightRevision.st_size) + " bytes. No file contents were read.";
  const auto type = DocumentType(leftPath);
  if (mode == CompareInspection::Text && !type.empty() && type == DocumentType(rightPath)) {
    auto receipt = InspectDocument(leftPath, rightPath, pair, control, std::string(type));
    verifyFile(leftPath, pair.leftRevision);
    verifyFile(rightPath, pair.rightRevision);
    return receipt;
  }
  const auto read = [&](const std::string &path, const struct stat &revision) {
    std::string bytes;
    ReadLocalPrefix(path, revision, static_cast<size_t>(revision.st_size),
                    [&](const char *data, size_t size) { bytes.append(data, size); }, control);
    return bytes;
  };
  const auto left = read(leftPath, pair.leftRevision);
  const auto right = read(rightPath, pair.rightRevision);
  const auto inspection = mode == CompareInspection::Bytes ? InspectBytes(left, right)
                                                          : InspectText(left, right, control);
  verifyFile(leftPath, pair.leftRevision);
  verifyFile(rightPath, pair.rightRevision);
  return inspection;
}

template<class Action>
std::string InspectionReceipt(const TransferControl &control, Action action) {
  try {
    control.Check();
    auto receipt = action();
    control.Check();
    return receipt;
  } catch (const Cancelled &) {
    return "File inspection cancelled.";
  } catch (const std::exception &error) {
    return std::string("File inspection unavailable: ") + error.what();
  }
}
}

std::string InspectComparedPair(const CompareResult &result, size_t index, CompareInspection mode,
                               const TransferControl &control) {
  if (!CanInspectComparedPair(result, index))
    return "Select a regular file present in both folders after a complete local comparison.";
  const auto &entry = result.entries[index];
  return InspectionReceipt(control, [&] {
    VerifyRoot(result.leftFolder);
    VerifyRoot(result.rightFolder);
    auto receipt = InspectObservedFiles(entry.left, entry.right, *entry.inspectionPair, mode, control,
                                       "Run the comparison again.");
    VerifyRoot(result.leftFolder);
    VerifyRoot(result.rightFolder);
    return receipt;
  });
}

std::string InspectSelectedPair(const SelectedInspectionPair &selection, CompareInspection mode,
                               const TransferControl &control) {
  return InspectionReceipt(control, [&] {
    const auto &left = selection[0], &right = selection[1];
    Need(left.path != right.path, "Select two different local regular-file paths.");
    const ComparedFilePair pair{SnapshotSelectedFile(left), SnapshotSelectedFile(right)};
    return InspectObservedFiles(left.path, right.path, pair, mode, control,
                               "Refresh the panel and select both files again.");
  });
}
} // namespace Listi
