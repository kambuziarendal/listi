// SPDX-License-Identifier: MIT
#include "TextConvert.h"
#include "TableConvert.h"
#include "TextEncoding.h"
#include "ExclusiveFileOutput.h"
#include "FileRevisionKey.h"
#include "DisplayPathBytes.h"
#include "VirtualFile.h"
#include <array>
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <istream>
#include <ostream>
#include <streambuf>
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

class FileInputBuffer : public std::streambuf {
public:
  FileInputBuffer(FILE *file, const Hooks &hooks) : file(file), hooks(hooks) { setg(buffer, buffer, buffer); }
protected:
  int_type underflow() override {
    Check(hooks);
    if (gptr() < egptr()) return traits_type::to_int_type(*gptr());
    const size_t count = fread(buffer, 1, sizeof(buffer), file);
    if (!count) {
      if (ferror(file)) throw std::runtime_error("Table input read failed.");
      return traits_type::eof();
    }
    setg(buffer, buffer, buffer + count);
    return traits_type::to_int_type(*gptr());
  }
private:
  FILE *file;
  const Hooks &hooks;
  char buffer[8192];
};

class FileOutputBuffer : public std::streambuf {
public:
  explicit FileOutputBuffer(FILE *file) : file(file) { setp(buffer, buffer + sizeof(buffer)); }
protected:
  int_type overflow(int_type value) override {
    if (Flush() != 0) return traits_type::eof();
    if (!traits_type::eq_int_type(value, traits_type::eof())) {
      *pptr() = traits_type::to_char_type(value);
      pbump(1);
    }
    return traits_type::not_eof(value);
  }
  int sync() override { return Flush(); }
private:
  int Flush() {
    const size_t size = size_t(pptr() - pbase());
    for (size_t written = 0; written < size;) {
      const size_t count = fwrite(pbase() + written, 1, size - written, file);
      if (!count) return -1;
      written += count;
    }
    setp(buffer, buffer + sizeof(buffer));
    return 0;
  }
  FILE *file;
  char buffer[8192];
};

void ConvertTableOne(const Job &job, const Hooks &hooks,
                     const EntryOutcome &row, TableDirection direction) {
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

  // Keep malformed input private until the complete table has parsed successfully.
  std::unique_ptr<FILE, decltype(&fclose)> staged(tmpfile(), fclose);
  if (!staged) throw std::runtime_error("Cannot create private table-conversion staging.");
  FileInputBuffer inputBuffer(input.get(), hooks);
  std::istream inputStream(&inputBuffer);
  inputStream.exceptions(std::ios::badbit);
  FileOutputBuffer outputBuffer(staged.get());
  std::ostream outputStream(&outputBuffer);
  outputStream.exceptions(std::ios::badbit | std::ios::failbit);
  ConvertTable(inputStream, outputStream, direction);
  if (outputBuffer.pubsync() || fflush(staged.get()) || ferror(staged.get()) ||
      fsync(fileno(staged.get())))
    throw std::runtime_error("Cannot finish private table-conversion staging.");
  FILE *inputFile = input.release();
  if (fclose(inputFile))
    throw std::runtime_error("Cannot close the selected table file after reading.");
  verifySource();
  verifyFolder();
  Check(hooks);
  const int stagedReadFd = dup(fileno(staged.get()));
  if (stagedReadFd < 0) throw std::runtime_error("Cannot open private table staging for publication.");
  FILE *stagedWriter = staged.release();
  if (fclose(stagedWriter)) {
    close(stagedReadFd);
    throw std::runtime_error("Cannot close private table staging before publication.");
  }
  std::unique_ptr<FILE, decltype(&fclose)> stagedInput(fdopen(stagedReadFd, "rb"), fclose);
  if (!stagedInput) {
    close(stagedReadFd);
    throw std::runtime_error("Cannot read private table staging.");
  }
  if (fseeko(stagedInput.get(), 0, SEEK_SET))
    throw std::runtime_error("Cannot rewind private table staging.");

  SaveExclusiveFile(folder.fd, Leaf(row.destination), source.st_mode & 0666, [&](int out) {
    char bytes[32768];
    for (;;) {
      Check(hooks);
      const size_t count = fread(bytes, 1, sizeof(bytes), stagedInput.get());
      if (count) {
        WriteOutputBytes(out, bytes, count);
        if (hooks.progress) hooks.progress(row.source, count);
      }
      if (count < sizeof(bytes)) {
        if (ferror(stagedInput.get())) throw std::runtime_error("Cannot read private table staging.");
        if (feof(stagedInput.get())) break;
        if (!count) throw std::runtime_error("Reading private table staging made no progress.");
      }
    }
    FILE *stagedFile = stagedInput.release();
    if (fclose(stagedFile))
      throw std::runtime_error("Cannot close private table staging after reading.");
    verifySource();
    verifyFolder();
    Check(hooks);
  }, verifyFolder);
}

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
  if (option == 16) return "CSV → TSV";
  if (option == 17) return "TSV → CSV";
  return option >= 0 && size_t(option) < choices.size() ? choices[option].label : nullptr;
}

Result RunTextConversion(const Job &job, const Hooks &hooks) {
  Result result;
  if (!TextConversionLabel(job.textOption) || job.sources.empty()) {
    result.errors.push_back("Missing text conversion choices or source files.");
    return result;
  }
  const bool table = job.textOption >= 16;
  const auto format = table ? TextFormat{} : choices[job.textOption].format;
  const TableDirection direction = job.textOption == 16
      ? TableDirection::CsvToTsv : TableDirection::TsvToCsv;
  const std::string suffix = table ? (job.textOption == 16 ? ".tsv" : ".csv")
                                   : std::string(EncodingSuffix(format.destination)) +
                                         (format.crlf ? "-crlf.txt" : "-lf.txt");
  for (const auto &source : job.sources)
    result.outcomes.push_back({source, Join(job.destination, Leaf(source) + suffix), "unprocessed", ""});
  for (auto &row : result.outcomes) {
    try {
      Check(hooks);
      if (table)
        ConvertTableOne(job, hooks, row, direction);
      else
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
