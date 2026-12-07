// SPDX-License-Identifier: MIT
#include "FileParts.h"
#include "FilePartCount.h"
#include "ExclusiveFileOutput.h"
#include "ManifestFiles.h"
#include "Sha256.h"
#include <algorithm>
#include <array>
#include <charconv>
#include <sstream>

namespace Listi {
using namespace ManifestFiles;
namespace {
constexpr char ManifestName[] = "manifest.listi-parts";

struct Part {
  std::string name;
  uint64_t size;
  std::string digest;
};
struct Set {
  uint64_t total;
  std::string digest;
  std::vector<Part> parts;
};

std::string PartName(size_t index) {
  const auto number = std::to_string(index + 1);
  return "part-" + std::string(5 - number.size(), '0') + number;
}
uint64_t Number(const std::string &field) {
  uint64_t n;
  const auto end = field.data() + field.size();
  const auto result = std::from_chars(field.data(), end, n);
  Require(result.ec == std::errc() && result.ptr == end, "Invalid number in parts manifest.");
  return n;
}
void CheckDigest(const std::string &hash) {
  Require(hash.size() == 64 && hash.find_first_not_of("0123456789abcdef") == std::string::npos,
          "Invalid SHA-256 digest in parts manifest.");
}
std::string Encode(const Set &set) {
  std::string text = "Listi-Parts-1 " + std::to_string(set.total) + " " + set.digest + " " +
                     std::to_string(set.parts.size()) + "\n";
  for (const auto &part : set.parts)
    text += part.name + " " + std::to_string(part.size) + " " + part.digest + "\n";
  return text;
}
Set Decode(const std::string &text) {
  Require(!text.empty() && text.back() == '\n', "Empty or incomplete parts manifest.");
  std::istringstream lines(text);
  std::string row, version, size, count, extra;
  std::getline(lines, row);
  std::istringstream header(row);
  Set set{};
  Require(bool(header >> version >> size >> set.digest >> count) && !(header >> extra) &&
          version == "Listi-Parts-1", "Invalid parts manifest header.");
  set.total = Number(size);
  CheckDigest(set.digest);
  const auto expected = Number(count);
  Require(expected <= MaxParts, "Parts manifest exceeds 10000 parts.");
  uint64_t remaining = set.total;
  while (std::getline(lines, row)) {
    Part part;
    std::istringstream fields(row);
    Require(set.parts.size() < expected, "Unexpected extra record in parts manifest.");
    const auto expectedName = PartName(set.parts.size());
    if (!(fields >> part.name >> size >> part.digest) || (fields >> extra))
      throw std::runtime_error("Malformed parts manifest record: expected " + expectedName + ".");
    if (part.name != expectedName)
      throw std::runtime_error("Incorrect part order in manifest: expected " + expectedName + ".");
    part.size = Number(size);
    Require(part.size && part.size <= remaining, "Invalid size in parts manifest.");
    CheckDigest(part.digest);
    remaining -= part.size;
    set.parts.push_back(std::move(part));
  }
  Require(set.parts.size() == expected && !remaining, "Incomplete parts manifest.");
  return set;
}
struct Input {
  Descriptor fd;
  struct stat revision;
  Input(int folder, const std::string &name, NodeIdentity expected = {})
      : fd(OpenFile(folder, name)) {
    if (fstat(fd.fd, &revision)) SystemError("Inspect " + name);
    CheckIdentity(revision, expected);
    Require(revision.st_size >= 0, "Invalid input size.");
  }
};
template <typename Consume>
void Stream(int fd, uint64_t bytes, const TransferControl &control, Consume consume) {
  std::array<char, 65536> buffer;
  while (bytes) {
    control.Check();
    const auto n = read(fd, buffer.data(), std::min<uint64_t>(bytes, buffer.size()));
    if (n < 0 && errno == EINTR) continue;
    if (n < 0) SystemError("Read input");
    Require(n > 0, "Input was truncated while reading.");
    consume(buffer.data(), size_t(n));
    control.Tick(n);
    bytes -= n;
  }
}
void CheckRevisions(int folder, const std::string &prefix, const std::vector<Part> &parts,
                    const std::vector<struct stat> &revisions, const TransferControl &control) {
  for (size_t i = 0; i < parts.size(); ++i) {
    control.Check();
    CheckNamed(folder, prefix, parts[i].name, revisions[i]);
  }
}
// BFS cannot atomically install a regular file without replacing its target.
// Reserve an explicit, durable sibling first: even a privileged reader can see
// after a process or system interruption that the output was not published.
class IncompleteMarker {
  const Destination &dest;
  std::string name;
  Descriptor pin{-1};
  struct stat revision{};
public:
  explicit IncompleteMarker(const Destination &destination) : dest(destination) {
    name = dest.leaf + ".listi-incomplete";
    if (name.size() > NAME_MAX) {
      Sha256 hash;
      hash.Update(dest.leaf.data(), dest.leaf.size());
      name = "Listi-incomplete-" + hash.Finish();
    }
    struct stat existing;
    const int folder = dest.directory.Descriptor();
    if (!fstatat(folder, dest.leaf.c_str(), &existing, AT_SYMLINK_NOFOLLOW))
      throw std::runtime_error(dest.leaf + ": already exists. No file was replaced.");
    if (errno != ENOENT) SystemError("Inspect output " + dest.leaf);
    SaveExclusiveFile(folder, name, 0600, [&](int fd) {
      const std::string text = "Incomplete Listi combine. Do not use the output while this marker exists.\n"
                               "Output filename: " + dest.leaf + "\n";
      WriteOutputBytes(fd, text.data(), text.size());
      pin.fd = dup(fd);
      if (pin.fd < 0 || fstat(fd, &revision)) SystemError("Pin incomplete marker");
    }, [&] { dest.directory.Verify(); });
  }
  void Verify() const {
    dest.directory.Verify();
    struct stat current;
    if (fstatat(dest.directory.Descriptor(), name.c_str(), &current, AT_SYMLINK_NOFOLLOW) ||
        !SameRevision(current, revision))
      throw std::runtime_error("Incomplete marker moved or changed: " + name);
  }
  void Remove() const {
    Verify();
    if (unlinkat(dest.directory.Descriptor(), name.c_str(), 0))
      SystemError("Remove incomplete marker " + name);
    dest.directory.Flush();
  }
  void RemoveIfOutputAbsent() const {
    struct stat current;
    if (fstatat(dest.directory.Descriptor(), dest.leaf.c_str(), &current, AT_SYMLINK_NOFOLLOW) &&
        errno == ENOENT) Remove();
  }
};

}

size_t SplitFile(const std::string &sourcePath, const std::string &setFolder, uint64_t partSize,
                 NodeIdentity expectedSource, const TransferControl &control, NodeIdentity expectedParent) {
  control.Check();
  Require(partSize > 0, "Part size must be greater than zero.");
  Destination src(sourcePath), dest(setFolder, expectedParent);
  Available(sourcePath);
  Input source(src.directory.Descriptor(), src.leaf, expectedSource);
  Set set{uint64_t(source.revision.st_size), {}, {}};
  Require(CountFileParts(set.total, partSize) <= MaxParts,
          "Choose a larger part size (at most 10000 parts).");
  if (mkdirat(dest.directory.Descriptor(), dest.leaf.c_str(), 0700))
    SystemError("Create new set folder " + setFolder);
  struct stat dir;
  if (fstatat(dest.directory.Descriptor(), dest.leaf.c_str(), &dir, AT_SYMLINK_NOFOLLOW))
    SystemError("Inspect new set folder");
  PinnedDirectory folder(setFolder, dir.st_dev, dir.st_ino);
  Sha256 whole;
  std::vector<struct stat> revisions;
  const auto checkFolders = [&] { dest.directory.Verify(); folder.Verify(); };
  // Only the manifest marks a complete set. Do not recursively erase a new
  // folder on failure; another writer may have placed unrelated files in it.
  for (uint64_t left = set.total; left;) {
    control.Check();
    Part part{PartName(set.parts.size()), std::min(partSize, left), {}};
    SaveExclusiveFile(folder.Descriptor(), part.name, 0600, [&](int output) {
      Sha256 sha;
      Stream(source.fd.fd, part.size, control, [&](const char *data, size_t n) {
        WriteOutputBytes(output, data, n);
        sha.Update(data, n);
        whole.Update(data, n);
      });
      part.digest = sha.Finish();
      struct stat written;
      if (fstat(output, &written)) SystemError("Inspect new part");
      revisions.push_back(written);
    }, checkFolders);
    left -= part.size;
    set.parts.push_back(std::move(part));
  }
  set.digest = whole.Finish();
  const std::string manifest = Encode(set);
  dest.directory.Flush();
  SaveExclusiveFile(folder.Descriptor(), ManifestName, 0600, [&](int fd) {
    CheckRevisions(folder.Descriptor(), setFolder + "/", set.parts, revisions, control);
    src.directory.Verify();
    CheckNamed(src.directory.Descriptor(), src.prefix, src.leaf, source.revision);
    checkFolders();
    control.Check();
    WriteOutputBytes(fd, manifest.data(), manifest.size());
    control.Check();
  }, checkFolders);
  return set.parts.size();
}

void CombineFileParts(const std::string &manifestPath, const std::string &outputPath,
                      NodeIdentity expectedManifest, const TransferControl &control, NodeIdentity expectedParent) {
  control.Check();
  Destination src(manifestPath), dest(outputPath, expectedParent);
  Available(manifestPath);
  const int folder = src.directory.Descriptor();
  Input manifest(folder, src.leaf, expectedManifest);
  Require(manifest.revision.st_size <= 2 * 1024 * 1024, "Parts manifest exceeds 2 MiB.");
  std::string text;
  Stream(manifest.fd.fd, manifest.revision.st_size, control,
         [&](const char *data, size_t n) { text.append(data, n); });
  const auto set = Decode(text);
  control.Check();
  IncompleteMarker marker(dest);
  try {
    control.Check();
    SaveExclusiveFile(dest.directory.Descriptor(), dest.leaf, 0600, [&](int output) {
      Sha256 whole;
      std::vector<struct stat> revisions;
      for (const auto &part : set.parts) {
        control.Check();
        Available(src.prefix + part.name);
        Input input(folder, part.name);
        if (uint64_t(input.revision.st_size) != part.size)
          throw std::runtime_error("Wrong size for " + part.name + ": expected " +
              std::to_string(part.size) + " bytes, found " + std::to_string(input.revision.st_size) + ".");
        Sha256 sha;
        Stream(input.fd.fd, part.size, control, [&](const char *data, size_t n) {
          WriteOutputBytes(output, data, n);
          sha.Update(data, n);
          whole.Update(data, n);
        });
        if (sha.Finish() != part.digest) throw std::runtime_error("SHA-256 mismatch: " + part.name);
        revisions.push_back(input.revision);
      }
      Require(whole.Finish() == set.digest, "Combined SHA-256 does not match the original.");
      CheckRevisions(folder, src.prefix, set.parts, revisions, control);
      CheckNamed(folder, src.prefix, src.leaf, manifest.revision);
      src.directory.Verify();
      dest.directory.Verify();
      control.Check();
      marker.Verify();
    }, [&] { dest.directory.Verify(); });
  } catch (const OutputAlreadyExists &) {
    // The exclusive open lost the race; the other writer owns the output.
    marker.Remove();
    throw;
  } catch (...) {
    marker.RemoveIfOutputAbsent();
    throw;
  }
  marker.Remove();
}
}
