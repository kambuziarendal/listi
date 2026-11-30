// SPDX-License-Identifier: MIT
#include "ChecksumManifest.h"
#include "DirectoryFinalization.h"
#include "ExclusiveFileOutput.h"
#include "Sha256.h"
#include "UnavailableVolume.h"
#include <algorithm>
#include <array>
#include <cerrno>
#include <charconv>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <limits.h>
#include <set>
#include <string_view>
#include <system_error>
#include <unistd.h>

namespace Listi {
namespace {
constexpr size_t MaxEntries = 10000, MaxManifestBytes = 16 * 1024 * 1024;
constexpr std::string_view Header = "# Listi SHA-256 v1: ";

void Require(bool condition, const char *message) {
  if (!condition) throw std::runtime_error(message);
}
void SystemError(const std::string &operation) {
  throw std::system_error(errno, std::generic_category(), operation);
}
struct Descriptor {
  int fd;
  explicit Descriptor(int value) : fd(value) {}
  Descriptor(const Descriptor &) = delete;
  ~Descriptor() { if (fd >= 0) close(fd); }
};

void Available(const std::string &path) {
  if (InterruptedVolumes().ContainsResolved(path))
    throw std::runtime_error(kUnavailableVolumeText);
}
std::string Parent(const std::string &path) {
  Require(!path.empty() && path.front() == '/' && path.back() != '/' &&
              path.find('\0') == std::string::npos,
          "Choose a local file.");
  const auto slash = path.rfind('/');
  return slash == 0 ? "/" : path.substr(0, slash);
}
std::string Canonical(const std::string &path) {
  char resolved[PATH_MAX];
  if (!realpath(path.c_str(), resolved)) SystemError("Resolve " + path);
  return resolved;
}
void CheckIdentity(const struct stat &st, NodeIdentity expected) {
  if (expected.device != -1 || expected.inode != -1)
    Require(int64_t(st.st_dev) == expected.device && int64_t(st.st_ino) == expected.inode,
            "The selected entry was replaced.");
}
bool SameRevision(const struct stat &a, const struct stat &b) {
  return a.st_dev == b.st_dev && a.st_ino == b.st_ino && a.st_mode == b.st_mode &&
         a.st_size == b.st_size && a.st_mtim.tv_sec == b.st_mtim.tv_sec &&
         a.st_mtim.tv_nsec == b.st_mtim.tv_nsec && a.st_ctim.tv_sec == b.st_ctim.tv_sec &&
         a.st_ctim.tv_nsec == b.st_ctim.tv_nsec;
}
void ValidateRelative(const std::string &name) {
  Require(name.size() < PATH_MAX && name.find('\0') == std::string::npos,
          "Invalid path in checksum manifest.");
  size_t start = 0;
  for (;;) {
    const auto end = name.find('/', start);
    const std::string_view part(name.data() + start,
        (end == std::string::npos ? name.size() : end) - start);
    Require(!part.empty() && part != "." && part != "..",
            "Manifest paths must stay inside their folder.");
    if (end == std::string::npos) return;
    start = end + 1;
  }
}

// All manifest names are opened relative to the pinned root; no symlink in
// an intermediate component can redirect a verification outside that tree.
int OpenFile(int root, const std::string &name) {
  int parent = root;
  Descriptor folder(-1);
  size_t start = 0;
  for (;;) {
    const auto slash = name.find('/', start);
    const auto leaf = name.substr(start, slash - start);
    if (slash == std::string::npos) {
      struct stat before;
      if (fstatat(parent, leaf.c_str(), &before, AT_SYMLINK_NOFOLLOW))
        SystemError("Inspect " + name);
      Require(S_ISREG(before.st_mode), "Not a regular file (links are not followed).");
      const int file = openat(parent, leaf.c_str(), O_RDONLY | O_NONBLOCK | O_NOFOLLOW | O_CLOEXEC);
      if (file < 0) SystemError("Read " + name);
      struct stat pinned;
      if (fstat(file, &pinned) || !SameRevision(before, pinned)) {
        close(file);
        throw std::runtime_error("File changed during open.");
      }
      return file;
    }
    const int child = openat(parent, leaf.c_str(), O_RDONLY | O_NOFOLLOW | O_DIRECTORY | O_CLOEXEC);
    if (child < 0) SystemError("Open containing folder of " + name);
    if (folder.fd >= 0) close(folder.fd);
    parent = folder.fd = child;
    start = slash + 1;
  }
}
void CheckNamed(int root, const std::string &prefix, const std::string &name,
                const struct stat &revision) {
  Available(prefix + name);
  Descriptor current(OpenFile(root, name));
  struct stat now;
  if (fstat(current.fd, &now) || !SameRevision(revision, now))
    throw std::runtime_error("File changed during the check; run it again.");
}
struct FileRead {
  struct stat revision;
  std::string value;
};
// For a checksum, stream only the size initially observed. A growing or
// truncated input must not loop forever or produce a successful comparison.
FileRead Read(int root, const std::string &prefix, const std::string &name, NodeIdentity expected,
              const TransferControl &control, bool manifest = false) {
  Available(prefix + name);
  Descriptor input(OpenFile(root, name));
  FileRead result{};
  if (fstat(input.fd, &result.revision)) SystemError("Inspect " + name);
  const auto size = result.revision.st_size;
  CheckIdentity(result.revision, expected);
  Require(size >= 0, "Invalid file size.");
  Require(!manifest || uint64_t(size) <= MaxManifestBytes, "Manifest exceeds 16 MiB.");
  Sha256 hash;
  std::array<char, 64 * 1024> block;
  for (off_t remaining = size; remaining > 0;) {
    control.Check();
    const auto count = read(input.fd, block.data(), std::min<off_t>(remaining, block.size()));
    if (count < 0 && errno == EINTR) continue;
    if (count < 0) SystemError("Read " + name);
    Require(count > 0, "File was truncated while reading.");
    if (manifest) result.value.append(block.data(), count);
    else hash.Update(block.data(), count);
    remaining -= count;
    control.Tick(count);
  }
  CheckNamed(root, prefix, name, result.revision);
  if (!manifest) result.value = hash.Finish();
  return result;
}

std::string EncodeLine(const std::string &digest, const std::string &name) {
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
Record DecodeLine(std::string_view line) {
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
std::vector<Record> Parse(const std::string &data) {
  Require(!data.empty() && data.back() == '\n', "Empty or incomplete SHA-256 manifest.");
  std::vector<Record> records;
  std::set<std::string> distinct;
  size_t expected = 0;
  for (size_t start = 0; start < data.size();) {
    const auto end = data.find('\n', start);
    std::string_view line(data.data() + start, end - start);
    if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
    if (start == 0 && line.substr(0, Header.size()) == Header) {
      const char *last = line.data() + line.size();
      auto count = std::from_chars(line.data() + Header.size(), last, expected);
      Require(count.ec == std::errc() && count.ptr == last && expected && expected <= MaxEntries,
              "Invalid manifest entry count.");
    } else {
      Require(records.size() < MaxEntries, "Manifest exceeds 10000 entries.");
      auto record = DecodeLine(line);
      Require(distinct.insert(record.name).second, "Duplicate name in SHA-256 manifest.");
      records.push_back(std::move(record));
    }
    start = end + 1;
  }
  Require(!records.empty() && (!expected || records.size() == expected),
          "Incomplete manifest: entry count does not match.");
  return records;
}

struct Destination {
  std::string parent, leaf, prefix;
  struct stat folder {};
  PinnedDirectory directory;
  static struct stat Identity(const std::string &path, NodeIdentity expected) {
    Available(path);
    struct stat st;
    if (stat(path.c_str(), &st)) SystemError("Inspect " + path);
    CheckIdentity(st, expected);
    return st;
  }
  Destination(const std::string &path, NodeIdentity expected = {})
      : parent(Parent(path)), leaf(path.substr(path.rfind('/') + 1)),
        folder(Identity(parent, expected)), directory(parent, folder.st_dev, folder.st_ino, true) {
    ValidateRelative(leaf);
    prefix = Canonical(parent);
    if (prefix.back() != '/') prefix += '/';
    directory.Verify();
  }
};
}

void CreateChecksumManifest(const std::string &path, const std::vector<std::string> &selected,
                           const std::map<std::string, NodeIdentity> &expected,
                           const TransferControl &control, NodeIdentity expectedFolder) {
  Require(!selected.empty() && selected.size() <= MaxEntries, "Choose 1 to 10000 local files.");
  Destination dest(path, expectedFolder);
  std::string output = std::string(Header) + std::to_string(selected.size()) + "\n";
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
    ValidateRelative(name);
    Require(distinct.insert(name).second, "Duplicate selected filename.");
    auto identity = expected.find(source);
    Require(expected.empty() || identity != expected.end(), "Selection identity is incomplete.");
    const auto file = Read(dest.directory.Descriptor(), dest.prefix, name,
        expected.empty() ? NodeIdentity{} : identity->second, control);
    revisions.emplace_back(name, file.revision);
    output += EncodeLine(file.value, name);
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
std::vector<ChecksumRow> VerifyChecksumManifest(const std::string &path,
                                               const TransferControl &control,
                                               NodeIdentity expectedManifest) {
  control.Check();
  Destination dest(path);
  auto manifest = Read(dest.directory.Descriptor(), dest.prefix, dest.leaf, expectedManifest, control, true);
  const auto records = Parse(manifest.value);
  std::vector<ChecksumRow> rows;
  std::vector<struct stat> revisions;
  for (const auto &record : records) {
    control.Check();
    ChecksumRow row{record.name, ChecksumStatus::Unreadable, {}};
    struct stat revision {};
    try {
      const auto file = Read(dest.directory.Descriptor(), dest.prefix, record.name, {}, control);
      row.status = file.value == record.digest ? ChecksumStatus::Match : ChecksumStatus::Changed;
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
  return rows;
}
}
