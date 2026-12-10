// SPDX-License-Identifier: MIT
#include "ArReader.h"
#include "ArFormat.h"
#include "ArchiveBackend.h"
#include "ArchiveVolumes.h"

#include <algorithm>
#include <array>
#include <cerrno>
#include <cctype>
#include <cstring>
#include <fcntl.h>
#include <limits>
#include <memory>
#include <set>
#include <string_view>
#include <sys/stat.h>
#include <unistd.h>

namespace Listi {
namespace {
using namespace ArFormat;
enum class Signature { Other, Normal, Thin };

Signature Detect(int fd) {
  std::array<char, kMagic.size()> bytes;
  if (ReadAt(fd, bytes.data(), bytes.size(), 0) != bytes.size())
    return Signature::Other;
  const std::string_view magic(bytes.data(), bytes.size());
  if (magic == kMagic)
    return Signature::Normal;
  if (magic == kThinMagic)
    return Signature::Thin;
  return Signature::Other;
}

void CheckRegularAr(int fd) {
  struct stat state;
  Require(fd >= 0 && !fstat(fd, &state) && S_ISREG(state.st_mode),
          "Cannot open Unix ar archive.");
  const auto signature = Detect(fd);
  Require(
      signature != Signature::Thin,
      "Thin ar libraries reference external files. Listi does not open or change them.");
  Require(signature == Signature::Normal, "Not a Unix ar archive.");
}

std::string_view TrimRight(std::string_view field) {
  while (!field.empty() && field.back() == ' ')
    field.remove_suffix(1);
  return field;
}

uint64_t Number(std::string_view field, unsigned base, bool optional = false) {
  field = TrimRight(field);
  while (!field.empty() && field.front() == ' ')
    field.remove_prefix(1);
  Require(optional || !field.empty(), "Unix ar header has an empty number.");
  uint64_t value = 0;
  for (unsigned char c : field) {
    Require(c >= '0' && c < '0' + base &&
                value <=
                    (std::numeric_limits<uint64_t>::max() - (c - '0')) / base,
            "Unix ar header has an invalid number.");
    value = value * base + (c - '0');
  }
  return value;
}

struct Member {
  std::string name;
  off_t offset = 0;
  uint64_t size = 0;
  int64_t modified = 0;
  uint64_t uid = 0, gid = 0;
  unsigned mode = 0;
  bool normalized = false;
};

struct Index {
  struct stat state {};
  std::vector<Member> members;
  bool bsd = false, gnu = false, symbolIndex = false;
};

std::string GnuName(const std::string &table, size_t start) {
  Require(start < table.size() &&
              (!start || table[start - 1] == '\n' || table[start - 1] == '\0'),
          "Unix ar name table has an invalid reference.");
  const auto end = table.find_first_of(std::string_view("\n\0", 2), start);
  Require(end != std::string::npos && end - start <= 32769,
          "Unix ar name table is invalid.");
  std::string name = table.substr(start, end - start);
  if (!name.empty() && table[end] == '\n' && name.back() == '/')
    name.pop_back();
  return name;
}

Index ReadIndex(int fd, const TransferControl &control) {
  control.Check();
  CheckRegularAr(fd);
  Index result;
  Require(!fstat(fd, &result.state) &&
              result.state.st_size >= off_t(kMagic.size()),
          "Cannot inspect Unix ar file size.");
  std::string table;
  bool haveTable = false;
  std::set<std::string> names;
  size_t nameBytes = 0;
  size_t headers = 0;
  for (off_t offset = kMagic.size(); offset < result.state.st_size;) {
    control.Check();
    Require(++headers <= kMaxMembers, "Unix ar has too many entries.");
    std::array<char, kHeaderSize> bytes;
    Require(result.state.st_size - offset >= off_t(bytes.size()),
            "Unix ar member header is truncated.");
    ReadExact(fd, bytes.data(), bytes.size(), offset);
    const std::string_view header(bytes.data(), bytes.size());
    Require(header.substr(58) == "`\n", "Unix ar member header is invalid.");
    const auto raw = TrimRight(header.substr(0, 16));
    const auto size = Number(header.substr(48, 10), 10);
    const auto dataOffset = offset + bytes.size();
    Require(size + (size % 2) <= uint64_t(result.state.st_size - dataOffset),
            "Unix ar member body or padding is truncated.");
    offset = dataOffset + size + (size % 2);
    if (raw == "//") {
      Require(!haveTable && size <= kMaxTableSize,
              "Unix ar name table is repeated or too large.");
      haveTable = true;
      result.gnu = true;
      table.resize(size);
      ReadExact(fd, table.data(), table.size(), dataOffset);
      continue;
    }
    if (SymbolIndex(raw)) {
      result.symbolIndex = true;
      continue;
    }
    Member member;
    member.offset = dataOffset;
    member.size = size;
    if (raw.substr(0, 3) == "#1/") {
      result.bsd = true;
      const auto length = Number(raw.substr(3), 10);
      Require(length && length <= size && length <= 32768,
              "BSD ar extended name has an invalid length.");
      member.name.resize(length);
      ReadExact(fd, member.name.data(), length, dataOffset);
      while (!member.name.empty() && member.name.back() == '\0')
        member.name.pop_back();
      member.offset += length;
      member.size -= length;
    } else if (!raw.empty() && raw.front() == '/') {
      result.gnu = true;
      member.name = GnuName(table, Number(raw.substr(1), 10));
    } else {
      if (!raw.empty() && raw.back() == '/') {
        result.gnu = true;
        member.name = raw.substr(0, raw.size() - 1);
      } else
        member.name = raw;
    }
    if (SymbolIndex(member.name)) {
      result.symbolIndex = true;
      continue;
    }
    Require(member.name.find('\0') == std::string::npos,
            "Unix ar entry has an invalid name.");
    const auto safe = SafeArchivePath(member.name.c_str());
    member.normalized = safe != member.name;
    member.name = safe;
    nameBytes += safe.size();
    Require(nameBytes <= kMaxTableSize,
            "Unix ar has too much member name data.");
    Require(
        !safe.empty() && names.insert(safe).second,
        "Unix ar has empty or duplicate member paths; nothing was extracted.");
    const auto mode = Number(header.substr(40, 8), 8, true);
    Require(mode <= 0177777 &&
                ((mode & S_IFMT) == 0 || (mode & S_IFMT) == S_IFREG),
            "Unix ar contains an unsupported member type.");
    member.mode = mode & 07777;
    member.modified = Number(header.substr(16, 12), 10, true);
    member.uid = Number(header.substr(28, 6), 10, true);
    member.gid = Number(header.substr(34, 6), 10, true);
    result.members.push_back(std::move(member));
  }
  for (const auto &member : result.members) {
    size_t slash = 0, depth = 0;
    while ((slash = member.name.find('/', slash)) != std::string::npos) {
      Require(++depth <= 64, "Unix ar exceeds the safe folder depth.");
      Require(!names.count(member.name.substr(0, slash++)),
              "Unix ar has conflicting file and folder paths.");
    }
  }
  std::sort(result.members.begin(), result.members.end(),
            [](const Member &a, const Member &b) { return a.name < b.name; });
  return result;
}

struct CachedIndex {
  std::string path;
  std::shared_ptr<const Index> index;
};
thread_local CachedIndex cached;

std::shared_ptr<const Index> OpenIndex(int fd, const std::string &path,
                                       const TransferControl &control) {
  control.Check();
  const bool scoped = ArchiveListingScopeActive();
  struct stat state;
  Require(!fstat(fd, &state), "Cannot inspect the opened Unix ar archive.");
  if (control.archiveVersion)
    CheckOpenedArchiveVersion(path, ArchivePasswordIdentity(state), control);
  if (scoped && cached.index && cached.path == path && SameState(state, cached.index->state)) {
    VerifySame(fd, path, state);
    return cached.index;
  }
  auto index = std::make_shared<const Index>(ReadIndex(fd, control));
  VerifySame(fd, path, index->state);
  if (scoped)
    cached = {path, index};
  return index;
}

bool Extension(const std::string &path, std::string_view ext) {
  const auto dot = path.find_last_of('.');
  if (dot == std::string::npos)
    return false;
  const auto suffix = std::string_view(path).substr(dot);
  return std::equal(
      suffix.begin(), suffix.end(), ext.begin(), ext.end(),
      [](unsigned char a, unsigned char b) { return std::tolower(a) == b; });
}

bool ObjectMember(int fd, const Member &member) {
  if (Extension(member.name, ".o") || Extension(member.name, ".obj"))
    return true;
  if (member.size < 4)
    return false;
  std::array<unsigned char, 18> bytes{};
  const auto count = std::min<uint64_t>(member.size, bytes.size());
  ReadExact(fd, bytes.data(), count, member.offset);
  const auto magic = (uint32_t(bytes[0]) << 24) | (uint32_t(bytes[1]) << 16) |
                     (uint32_t(bytes[2]) << 8) | bytes[3];
  switch (magic) {
  case 0x7f454c46: // ELF ET_REL, not executables or shared libraries.
    return count >= 18 &&
           ((bytes[5] == 1 && bytes[16] == 1 && bytes[17] == 0) ||
            (bytes[5] == 2 && bytes[16] == 0 && bytes[17] == 1));
  case 0x4243c0de: // LLVM bitcode used for link-time optimization.
  case 0xdec0170b:
    return true;
  case 0xfeedface: // Mach-O MH_OBJECT.
  case 0xfeedfacf:
    return count >= 16 && bytes[12] == 0 && bytes[13] == 0 && bytes[14] == 0 &&
           bytes[15] == 1;
  case 0xcefaedfe:
  case 0xcffaedfe:
    return count >= 16 && bytes[12] == 1 && bytes[13] == 0 && bytes[14] == 0 &&
           bytes[15] == 0;
  default:
    return false;
  }
}

} // namespace

void ClearArReadCache() { cached = {}; }

bool ArRecognized(const std::string &path) {
  FD fd{open(path.c_str(), O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC)};
  struct stat state;
  return fd.value >= 0 && !fstat(fd.value, &state) && S_ISREG(state.st_mode) &&
         Detect(fd.value) != Signature::Other;
}

std::string ArOpen(const std::string &path, const TransferControl &control) {
  control.Check();
  FD fd{open(path.c_str(), O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC)};
  struct stat state;
  if (fd.value < 0 || fstat(fd.value, &state) || !S_ISREG(state.st_mode) ||
      Detect(fd.value) == Signature::Other)
    return "";
  CheckRegularAr(fd.value);
  return Location{"archive", "", "/", path}.URL();
}

std::vector<FileEntry> ArList(const Location &location,
                              const TransferControl &control) {
  FD fd{open(location.archive.c_str(),
             O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC)};
  const auto index = OpenIndex(fd.value, location.archive, control);
  const auto prefix = location.path == "/" ? "" : location.path.substr(1) + "/";
  std::map<std::string, FileEntry> children;
  const auto byName = [](const Member &member, std::string_view name) {
    return member.name < name;
  };
  auto first = std::lower_bound(index->members.begin(), index->members.end(),
                                prefix, byName);
  for (; first != index->members.end() &&
         !first->name.compare(0, prefix.size(), prefix);
       ++first) {
    control.Check();
    const auto &member = *first;
    const auto relative = member.name.substr(prefix.size());
    const auto slash = relative.find('/');
    const auto leaf = relative.substr(0, slash);
    if (children.count(leaf))
      continue;
    const bool directory = slash != std::string::npos;
    FileEntry entry;
    entry.name = leaf;
    entry.path = ChildLocation(location.URL(), leaf);
    entry.directory = directory;
    entry.permissions = directory ? 0755 : member.mode & 0777;
    entry.size = directory ? 0 : member.size;
    entry.modifiedKnown = !directory;
    entry.modified = directory ? 0 : member.modified;
    children.emplace(leaf, std::move(entry));
  }
  VerifySame(fd.value, location.archive, index->state);
  if (!prefix.empty() && children.empty()) {
    const auto folder = std::string_view(prefix).substr(0, prefix.size() - 1);
    const auto member =
        std::lower_bound(index->members.begin(), index->members.end(), folder,
                         byName);
    if (member != index->members.end() && member->name == folder)
      throw std::runtime_error("Archive member is not a folder.");
    throw std::runtime_error("Archive folder does not exist.");
  }
  std::vector<FileEntry> entries;
  for (auto &entry : children)
    entries.push_back(std::move(entry.second));
  return entries;
}

void ArRead(const Location &location, const DataSink &sink,
            const TransferControl &control) {
  FD fd{open(location.archive.c_str(),
             O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC)};
  const auto index = OpenIndex(fd.value, location.archive, control);
  const auto wanted = location.path.substr(1);
  const auto found =
      std::lower_bound(index->members.begin(), index->members.end(), wanted,
                       [](const Member &member, const std::string &name) {
                         return member.name < name;
                       });
  Require(found != index->members.end() && found->name == wanted,
          "Unix ar member no longer exists.");
  std::vector<char> buffer(65536);
  for (uint64_t at = 0; at < found->size;) {
    control.Check();
    const auto count = std::min<uint64_t>(buffer.size(), found->size - at);
    ReadExact(fd.value, buffer.data(), count, found->offset + at);
    sink(buffer.data(), count);
    control.Tick(count);
    at += count;
  }
  VerifySame(fd.value, location.archive, index->state);
}

std::string ArEditFormat(int fd, const std::string &path, const Hooks &hooks) {
  if (Detect(fd) == Signature::Other)
    return "";
  Require(
      !Extension(path, ".deb"),
      "Debian packages can be browsed and extracted, but not rebuilt as ordinary ar archives.");
  Require(
      !Extension(path, ".a") && !Extension(path, ".lib"),
      "Static libraries can be browsed and extracted, but Listi cannot rebuild their linker metadata.");
  const TransferControl control{hooks.proceed, {}};
  const auto index = ReadIndex(fd, control);
  Require(
      !index.symbolIndex,
      "Indexed ar libraries can be browsed and extracted, but Listi cannot rebuild their linker metadata.");
  Require(!(index.gnu && index.bsd),
          "Listi cannot preserve the layout of this mixed GNU/BSD ar archive.");
  for (const auto &member : index.members) {
    control.Check();
    Require(
        member.name != "debian-binary",
        "Debian packages can be browsed and extracted, but not rebuilt as ordinary ar archives.");
    Require(
        !ObjectMember(fd, member),
        "Ar archives with object files can be browsed and extracted, but Listi cannot rebuild library metadata.");
    Require(!member.normalized && member.name.find('/') == std::string::npos,
            "Listi can edit ordinary flat ar archives only.");
    Require(
        !member.uid && !member.gid && !(member.mode & 07000),
        "Listi cannot preserve this ar archive's member ownership or special permissions.");
  }
  VerifySame(fd, path, index.state);
  return index.bsd || (!index.gnu && !index.members.empty()) ? "ar-bsd" : "ar";
}
} // namespace Listi
