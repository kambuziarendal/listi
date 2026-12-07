// SPDX-License-Identifier: MIT
#include "ChecksumManifest.h"
#include "JobReportStore.h"
#include "FileRevisionKey.h"
#include "Crc32.h"
#include "ManifestFiles.h"
#include "ExclusiveFileOutput.h"
#include "Sha256.h"
#include "UnavailableVolume.h"
#include <algorithm>
#include <array>
#include <cerrno>
#include <charconv>
#include <cstdlib>
#include <cstdio>
#include <fcntl.h>
#include <limits.h>
#include <map>
#include <set>
#include <string_view>
#include <system_error>
#include <unistd.h>

namespace Listi {
using namespace ManifestFiles;
namespace {
constexpr size_t MaxEntries = 10000, MaxManifestBytes = 16 * 1024 * 1024;
std::string_view CountHeader(ChecksumFormat format) {
  return format == ChecksumFormat::Sfv ? "; Listi SFV v1: " : "# Listi SHA-256 v1: ";
}

struct FileRead {
  struct stat revision;
  std::string value;
};
// For a checksum, stream only the size initially observed. A growing or
// truncated input must not loop forever or produce a successful comparison.
FileRead Read(int root, const std::string &prefix, const std::string &name, NodeIdentity expected,
              const TransferControl &control, ChecksumFormat format, bool manifest = false,
              const struct stat *listed = nullptr) {
  Available(prefix + name);
  Descriptor input(OpenFile(root, name));
  FileRead result{};
  if (fstat(input.fd, &result.revision)) SystemError("Inspect " + name);
  const auto size = result.revision.st_size;
  CheckIdentity(result.revision, expected);
  if (listed) Require(SameRevision(*listed, result.revision), "File changed since listing.");
  Require(size >= 0, "Invalid file size.");
  Require(!manifest || uint64_t(size) <= MaxManifestBytes, "Manifest exceeds 16 MiB.");
  Sha256 hash;
  uint32_t crc = 0;
  std::array<char, 64 * 1024> block;
  for (off_t remaining = size; remaining > 0;) {
    control.Check();
    const auto count = read(input.fd, block.data(), std::min<off_t>(remaining, block.size()));
    if (count < 0 && errno == EINTR) continue;
    if (count < 0) SystemError("Read " + name);
    Require(count > 0, "File was truncated while reading.");
    if (manifest) result.value.append(block.data(), count);
    else if (format == ChecksumFormat::Sfv) crc = UpdateCrc32(crc, block.data(), count);
    else hash.Update(block.data(), count);
    remaining -= count;
    control.Tick(count);
  }
  CheckNamed(root, prefix, name, result.revision);
  if (!manifest) {
    if (format == ChecksumFormat::Sfv) {
      char digest[9];
      std::snprintf(digest, sizeof(digest), "%08X", unsigned(crc));
      result.value = digest;
    } else result.value = hash.Finish();
  }
  return result;
}

std::string EncodeSha256Line(const std::string &digest, const std::string &name) {
  const bool escaped = name.find_first_of("\\\r\n") != std::string::npos;
  std::string line = (escaped ? "\\" : "") + digest + "  ./";
  for (char c : name) {
    switch (c) {
    case '\\': line += "\\\\"; break;
    case '\r': line += "\\r"; break;
    case '\n': line += "\\n"; break;
    default: line += c;
    }
  }
  return line + "\n";
}
struct Record { std::string name, digest; };
Record DecodeSha256Line(std::string_view line) {
  const bool escaped = !line.empty() && line.front() == '\\';
  if (escaped) line.remove_prefix(1);
  Require(line.size() > 66 && line[64] == ' ' && (line[65] == '*' || line[65] == ' '),
          "Invalid SHA-256 manifest record.");
  Record record{{}, std::string(line.substr(0, 64))};
  for (char &c : record.digest) {
    if (c >= 'A' && c <= 'F') c += 'a' - 'A';
    Require((c >= 'a' && c <= 'f') || (c >= '0' && c <= '9'), "Invalid SHA-256 digest.");
  }
  for (size_t i = 66; i < line.size(); ++i) {
    char c = line[i];
    if (escaped && c == '\\') {
      Require(++i < line.size(), "Incomplete filename escape.");
      c = line[i];
      Require(c == 'n' || c == 'r' || c == '\\', "Invalid filename escape.");
      if (c == 'n') c = '\n';
      else if (c == 'r') c = '\r';
    }
    record.name += c;
  }
  if (record.name.compare(0, 2, "./") == 0) record.name.erase(0, 2);
  ValidateRelative(record.name);
  return record;
}
// SFV has no escapes: backslash in an imported record is a directory
// separator, never a literal filename byte. Don't emit lossy local names.
void ValidateSfvName(const std::string &name) {
  ValidateRelative(name);
  Require(name.front() != ' ' && name.back() != ' ' &&
          name.find_first_of("\\:") == std::string::npos &&
          std::none_of(name.begin(), name.end(), [](unsigned char c) { return c < 32 || c == 127; }),
          "Filename cannot be represented unambiguously in an SFV manifest.");
}
Record DecodeSfvLine(std::string_view line) {
  const auto last = line.find_last_not_of(" \t");
  Require(last != std::string_view::npos && last >= 9, "Invalid SFV record.");
  const auto separator = last - 8;
  Require(line[separator] == ' ' || line[separator] == '\t', "SFV record needs an eight-digit CRC.");
  Record record{std::string(line.substr(0, separator)), std::string(line.substr(separator + 1, 8))};
  for (char &c : record.digest) {
    if (c >= 'a' && c <= 'f') c -= 'a' - 'A';
    Require((c >= 'A' && c <= 'F') || (c >= '0' && c <= '9'), "Invalid CRC-32 digest.");
  }
  std::replace(record.name.begin(), record.name.end(), '\\', '/');
  if (record.name.compare(0, 2, "./") == 0) record.name.erase(0, 2);
  ValidateSfvName(record.name);
  return record;
}
std::vector<Record> Parse(const std::string &data, ChecksumFormat format) {
  const bool sfv = format == ChecksumFormat::Sfv;
  Require(!data.empty() && (sfv || data.back() == '\n'), "Empty or incomplete checksum manifest.");
  const auto header = CountHeader(format);
  std::vector<Record> records;
  std::map<std::string, size_t> firstLine;
  size_t expected = 0;
  for (size_t start = 0, lineNumber = 1; start < data.size(); ++lineNumber) {
    auto end = data.find('\n', start);
    if (end == std::string::npos) end = data.size();
    std::string_view line(data.data() + start, end - start);
    if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
    if (sfv && start == 0 && line.substr(0, 3) == "\xef\xbb\xbf") line.remove_prefix(3);
    if (start == 0 && line.substr(0, header.size()) == header) {
      const char *last = line.data() + line.size();
      auto count = std::from_chars(line.data() + header.size(), last, expected);
      Require(count.ec == std::errc() && count.ptr == last && expected && expected <= MaxEntries,
              "Invalid manifest entry count.");
    } else if (!sfv || (!line.empty() && line.front() != ';' &&
                         line.find_first_not_of(" \t") != std::string_view::npos)) {
      Require(records.size() < MaxEntries, "Manifest exceeds 10000 entries.");
      auto record = sfv ? DecodeSfvLine(line) : DecodeSha256Line(line);
      const auto [first, inserted] = firstLine.emplace(record.name, lineNumber);
      if (!inserted)
        throw std::runtime_error("Duplicate name on manifest line " + std::to_string(lineNumber) +
                                 " (first listed on line " + std::to_string(first->second) + ").");
      records.push_back(std::move(record));
    }
    start = end + 1;
  }
  if (expected && records.size() != expected)
    throw std::runtime_error("Manifest entry count mismatch: expected " + std::to_string(expected) +
                             ", found " + std::to_string(records.size()) + ".");
  Require(!records.empty(), "Manifest contains no checksum entries.");
  return records;
}

}

std::string VerifiedFileSha256(int root, const std::string &prefix, const std::string &relative,
                               const struct stat &listed, const TransferControl &control) {
  ValidateRelative(relative);
  return Read(root, prefix, relative, {}, control, ChecksumFormat::Sha256, false, &listed).value;
}

void CreateChecksumManifest(const std::string &path, const std::vector<std::string> &selected,
                           const std::map<std::string, NodeIdentity> &expected,
                           const TransferControl &control, NodeIdentity expectedFolder, ChecksumFormat format) {
  Require(!selected.empty() && selected.size() <= MaxEntries, "Choose 1 to 10000 local files.");
  Destination dest(path, expectedFolder);
  std::string output = std::string(CountHeader(format)) + std::to_string(selected.size()) + "\n";
  std::vector<std::pair<std::string, struct stat>> revisions;
  std::set<std::string> distinct;
  for (const auto &source : selected) {
    control.Check();
    Available(source);
    auto parent = Canonical(Parent(source));
    if (parent.back() != '/') parent += '/';
    const auto absolute = parent + source.substr(source.rfind('/') + 1);
    Require(absolute.compare(0, dest.prefix.size(), dest.prefix) == 0,
            "Save the manifest in a folder containing all selected files.");
    const auto name = absolute.substr(dest.prefix.size());
    if (format == ChecksumFormat::Sfv) ValidateSfvName(name);
    else ValidateRelative(name);
    Require(distinct.insert(name).second, "Duplicate selected filename.");
    auto identity = expected.find(source);
    Require(expected.empty() || identity != expected.end(), "Selection identity is incomplete.");
    const auto file = Read(dest.directory.Descriptor(), dest.prefix, name,
        expected.empty() ? NodeIdentity{} : identity->second, control, format);
    revisions.emplace_back(name, file.revision);
    // A bare leading semicolon starts an SFV comment, not a filename.
    if (format == ChecksumFormat::Sfv && name.front() == ';') output += "./";
    output += format == ChecksumFormat::Sfv ? name + " " + file.value + "\n"
                                            : EncodeSha256Line(file.value, name);
    Require(output.size() <= MaxManifestBytes, "Manifest would exceed 16 MiB.");
  }
  auto checkSelection = [&] {
    for (size_t i = 0; i < selected.size(); ++i) {
      control.Check();
      Available(selected[i]);
      struct stat current;
      if (lstat(selected[i].c_str(), &current) || !SameRevision(current, revisions[i].second))
        throw std::runtime_error("Selected file changed: " + selected[i]);
      CheckNamed(dest.directory.Descriptor(), dest.prefix, revisions[i].first, revisions[i].second);
    }
    dest.directory.Verify();
  };
  checkSelection();
  SaveExclusiveFile(dest.directory.Descriptor(), dest.leaf, 0666, [&](int fd) {
    WriteOutputBytes(fd, output.data(), output.size());
    checkSelection();
  }, [&] { dest.directory.Verify(); });
}
ReceiptResult SaveCopyReceipt(const std::string &path, const JobReportStore &report,
                              const TransferControl &control, NodeIdentity expectedFolder) {
  Require(report.CanSaveReceipt(), "Not a copy to a local folder.");
  Destination dest(path, expectedFolder);
  Require(Canonical(report.copyDestination) == Canonical(dest.parent),
          "Save the receipt in the job's destination folder.");
  CheckIdentity(dest.folder, report.copyFolder);
  std::string prefix = report.copyDestination;
  if (prefix.back() != '/') prefix += '/';
  ReceiptResult result;
  std::string records;
  std::map<std::string, struct stat> accepted;
  auto omit = [&](const std::string &name, const std::string &reason) {
    ++result.omitted;
    if (result.examples.size() < 100)
      result.examples.push_back({name, ChecksumStatus::Unreadable, reason});
  };
  for (size_t start = 0;; start += JobReportStore::kPageSize) {
    control.Check();
    const auto page = report.Page(start, JobReportStore::kPageSize);
    Require(!page.incomplete, "Job report incomplete; no receipt saved.");
    for (const auto &row : page.outcomes) {
      control.Check();
      if (row.status != "copied" || row.deliveredSha256.empty()) {
        omit(row.destination.empty() ? row.source : row.destination,
             row.status == "copied" ? "Not a confirmed regular-file delivery." : OutcomeLabel(row.status));
        continue;
      }
      std::string name = row.destination;
      FileRead file;
      try {
        Require(name.compare(0, prefix.size(), prefix) == 0, "Outside job destination.");
        name.erase(0, prefix.size());
        ValidateRelative(name);
        file = Read(dest.directory.Descriptor(), dest.prefix, name, {}, control, ChecksumFormat::Sha256);
        Require(FileRevisionKey(file.revision) == row.deliveredRevision &&
                file.value == row.deliveredSha256, "Changed since delivery.");
        Require(!accepted.count(name), "Already represented in this receipt.");
      } catch (const std::runtime_error &e) {
        omit(name, e.what());
        continue;
      }
      accepted.emplace(name, file.revision);
      records += EncodeSha256Line(row.deliveredSha256, name);
      Require(accepted.size() <= MaxEntries && records.size() + 64 <= MaxManifestBytes,
              "Receipt exceeds manifest limits; no receipt saved.");
    }
    if (page.total - start <= JobReportStore::kPageSize) break;
  }
  if (accepted.empty()) return result;
  const auto header = std::string(CountHeader(ChecksumFormat::Sha256)) + std::to_string(accepted.size()) + "\n";
  dest.directory.Verify();
  SaveExclusiveFile(dest.directory.Descriptor(), dest.leaf, 0666, [&](int fd) {
    WriteOutputBytes(fd, header.data(), header.size());
    WriteOutputBytes(fd, records.data(), records.size());
    for (const auto &[name, revision] : accepted) {
      control.Check();
      CheckNamed(dest.directory.Descriptor(), dest.prefix, name, revision);
    }
    dest.directory.Verify();
  }, [&] { dest.directory.Verify(); });
  result.saved = accepted.size();
  return result;
}

std::vector<ChecksumRow> VerifyChecksumManifest(const std::string &path,
                                               const TransferControl &control,
                                               NodeIdentity expectedManifest, ChecksumFormat format, ContentCoverage *coverage) {
  control.Check();
  Destination dest(path);
  auto manifest = Read(dest.directory.Descriptor(), dest.prefix, dest.leaf, expectedManifest, control, format, true);
  const auto records = Parse(manifest.value, format);
  std::vector<ChecksumRow> rows;
  std::vector<struct stat> revisions;
  for (const auto &record : records) {
    control.Check();
    ChecksumRow row{record.name, ChecksumStatus::Unreadable, {}};
    struct stat revision {};
    try {
      const auto file = Read(dest.directory.Descriptor(), dest.prefix, record.name, {}, control, format);
      row.status = file.value == record.digest ? ChecksumStatus::Match : ChecksumStatus::Changed;
      if (row.status == ChecksumStatus::Changed)
        row.detail = "Expected: " + record.digest + "; observed: " + file.value;
      revision = file.revision;
    } catch (const std::system_error &error) {
      if (error.code().value() == ENOENT) row.status = ChecksumStatus::Missing;
      row.detail = error.what();
    } catch (const std::runtime_error &error) {
      row.detail = error.what();
    }
    rows.push_back(std::move(row));
    revisions.push_back(revision);
  }
  // An early match can cease being true while a later large file is hashed.
  for (size_t i = 0; i < rows.size(); ++i) {
    control.Check();
    auto &row = rows[i];
    if (row.status != ChecksumStatus::Match) continue;
    try {
      CheckNamed(dest.directory.Descriptor(), dest.prefix, row.name, revisions[i]);
    } catch (const std::system_error &error) {
      row.status = error.code().value() == ENOENT ? ChecksumStatus::Missing : ChecksumStatus::Unreadable;
      row.detail = error.what();
    } catch (const std::runtime_error &error) {
      row.status = ChecksumStatus::Unreadable;
      row.detail = error.what();
    }
  }
  control.Check();
  struct stat now;
  Available(path);
  dest.directory.Verify();
  if (lstat(path.c_str(), &now) || !SameRevision(now, manifest.revision))
    throw std::runtime_error("Manifest changed while verifying. Run verification again.");
  if (coverage) {
    ContentCoverage observed;
    if (format == ChecksumFormat::Sha256) {
      std::set<std::string_view> requested, found;
      for (size_t i = 0; i < records.size(); ++i) {
        requested.insert(records[i].digest);
        if (rows[i].status == ChecksumStatus::Match) found.insert(records[i].digest);
      }
      observed = {found.size(), requested.size()};
    }
    *coverage = observed;
  }
  return rows;
}
}
