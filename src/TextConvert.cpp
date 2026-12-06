// SPDX-License-Identifier: MIT
#include "TextConvert.h"
#include "TextEncoding.h"
#include "ExclusiveFileOutput.h"
#include "FileRevisionKey.h"
#include "DisplayPathBytes.h"
#include "VirtualFile.h"
#include <array>
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <unistd.h>

namespace Listi {
namespace {
using E = TextEncoding;
struct Choice {
  const char *label;
  TextFormat format;
};
constexpr std::array<Choice, 16> choices{{
    {"Windows-1252 → UTF-8 (LF)", {E::Windows1252, E::Utf8, false}},
    {"Windows-1252 → UTF-8 (CRLF)", {E::Windows1252, E::Utf8, true}},
    {"Windows-1252 → Windows-1252 (LF)", {E::Windows1252, E::Windows1252, false}},
    {"Windows-1252 → Windows-1252 (CRLF)", {E::Windows1252, E::Windows1252, true}},
    {"UTF-8 → UTF-8 (LF)", {E::Utf8, E::Utf8, false}},
    {"UTF-8 → UTF-8 (CRLF)", {E::Utf8, E::Utf8, true}},
    {"UTF-8 → Windows-1252 (LF)", {E::Utf8, E::Windows1252, false}},
    {"UTF-8 → Windows-1252 (CRLF)", {E::Utf8, E::Windows1252, true}},
    {"UTF-16LE → UTF-8 (LF)", {E::Utf16LE, E::Utf8, false}},
    {"UTF-16BE → UTF-8 (LF)", {E::Utf16BE, E::Utf8, false}},
    {"UTF-8 → UTF-16LE (LF)", {E::Utf8, E::Utf16LE, false}},
    {"UTF-8 → UTF-16BE (LF)", {E::Utf8, E::Utf16BE, false}},
    {"UTF-16LE → UTF-8 (CRLF)", {E::Utf16LE, E::Utf8, true}},
    {"UTF-16BE → UTF-8 (CRLF)", {E::Utf16BE, E::Utf8, true}},
    {"UTF-8 → UTF-16LE (CRLF)", {E::Utf8, E::Utf16LE, true}},
    {"UTF-8 → UTF-16BE (CRLF)", {E::Utf8, E::Utf16BE, true}}}};

const char *EncodingSuffix(E encoding) {
  switch (encoding) {
    case E::Windows1252: return ".cp1252";
    case E::Utf8: return ".utf8";
    case E::Utf16LE: return ".utf16le";
    case E::Utf16BE: return ".utf16be";
  }
  throw std::logic_error("Unknown text output encoding.");
}

void Check(const Hooks &hooks) {
  if (hooks.proceed && !hooks.proceed()) throw Cancelled{};
}

struct Directory {
  int fd;
  ~Directory() { if (fd >= 0) close(fd); }
};

void ConvertOne(const Job &job, const Hooks &hooks, const EntryOutcome &row, TextFormat format) {
  const auto leaf = Leaf(row.source);
  if (row.source != Join(job.destination, leaf))
    throw std::runtime_error("The source is not in the selected folder.");
  Directory folder{open(job.destination.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC)};
  auto sameFolder = [&](const struct stat &st) {
    return st.st_dev == job.expectedDestination.device && st.st_ino == job.expectedDestination.inode;
  };
  auto verifyFolder = [&] {
    struct stat now;
    if (stat(job.destination.c_str(), &now) || !sameFolder(now))
      throw std::runtime_error("The destination folder changed.");
  };
  struct stat pinned;
  if (folder.fd < 0 || fstat(folder.fd, &pinned) || !sameFolder(pinned))
    throw std::runtime_error("The destination folder changed or is unavailable.");
  const int fd = openat(folder.fd, leaf.c_str(), O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
  if (fd < 0) throw std::runtime_error("Cannot open the selected text file.");
  std::unique_ptr<FILE, decltype(&fclose)> input(fdopen(fd, "rb"), fclose);
  if (!input) {
    close(fd);
    throw std::runtime_error("Cannot read the selected text file.");
  }
  const auto &revision = job.textRevisions.at(row.source);
  const auto &id = job.expectedSources.at(row.source);
  struct stat source;
  if (fstat(fd, &source) || !S_ISREG(source.st_mode) || source.st_dev != id.device ||
      source.st_ino != id.inode || FileRevisionKey(source) != revision)
    throw std::runtime_error("The selected text file changed. Select it again.");
  auto verifySource = [&] {
    struct stat current;
    if (fstatat(folder.fd, leaf.c_str(), &current, AT_SYMLINK_NOFOLLOW) ||
        FileRevisionKey(current) != revision)
      throw std::runtime_error("The selected text file changed during conversion.");
  };
  // Validate the entire conversion before claiming the output. A second streaming
  // pass on the pinned source avoids storing a large intermediate file in /tmp.
  TranscodeText(input.get(), format, [&](std::string_view) { Check(hooks); });
  verifySource();
  verifyFolder();
  Check(hooks);
  if (fseeko(input.get(), 0, SEEK_SET)) throw std::runtime_error("Cannot rewind the selected text file.");
  SaveExclusiveFile(folder.fd, Leaf(row.destination), source.st_mode & 0666, [&](int out) {
    TranscodeText(input.get(), format, [&](std::string_view bytes) {
      Check(hooks);
      WriteOutputBytes(out, bytes.data(), bytes.size());
      if (hooks.progress) hooks.progress(row.source, bytes.size());
    });
    verifySource();
    verifyFolder();
    Check(hooks);
  }, verifyFolder);
}
}

const char *TextConversionLabel(int option) {
  return option >= 0 && size_t(option) < choices.size() ? choices[option].label : nullptr;
}

Result RunTextConversion(const Job &job, const Hooks &hooks) {
  Result result;
  if (!TextConversionLabel(job.textOption) || job.sources.empty()) {
    result.errors.push_back("Missing text conversion choices or source files.");
    return result;
  }
  const auto format = choices[job.textOption].format;
  std::string suffix = EncodingSuffix(format.destination);
  suffix += format.crlf ? "-crlf.txt" : "-lf.txt";
  for (const auto &source : job.sources)
    result.outcomes.push_back({source, Join(job.destination, Leaf(source) + suffix), "unprocessed", ""});
  for (auto &row : result.outcomes) {
    try {
      Check(hooks);
      ConvertOne(job, hooks, row, format);
    } catch (const Cancelled &) {
      result.cancelled = true;
      row.status = "cancelled";
      break;
    } catch (const std::exception &error) {
      row.status = dynamic_cast<const OutputNotConfirmed *>(&error) ? "unconfirmed" : "failed";
      row.detail = error.what();
      result.errors.push_back(DisplayPathBytes(row.source) + ": " + row.detail);
      if (hooks.fileFailed) hooks.fileFailed(row.source, row.detail);
      continue;
    }
    row.status = "converted";
    ++result.completed;
    result.completedRoots.emplace_back(row.source, row.destination);
    if (hooks.fileDone) hooks.fileDone(row.source, row.destination);
  }
  return result;
}
}
