// SPDX-License-Identifier: MIT
#include "Fat32CopyCheck.h"
#include "DisplayPathBytes.h"
#include <algorithm>
#include <cerrno>
#include <cstring>
#include <cstdio>
#include <dirent.h>
#include <fcntl.h>
#include <memory>
#include <strings.h>
#include <sys/utsname.h>
#include <unordered_map>
#include <unistd.h>

namespace Listi {
namespace {
struct Descriptor {
  int fd;
  ~Descriptor() { if (fd >= 0) close(fd); }
};
uint32_t Le16(const uint8_t *p) {
  return p[0] | (uint32_t(p[1]) << 8);
}
uint32_t Le32(const uint8_t *p) {
  return Le16(p) | (Le16(p + 2) << 16);
}
// Require the FAT32 BPB layout *and* FAT32's data cluster range. Cross-check
// the data geometry against the live FAT driver's count of allocation blocks.
bool Fat32Geometry(const uint8_t *boot, const fs_info &volume) {
  const auto sector = Le16(boot + 11), perCluster = uint32_t(boot[13]);
  const auto reserved = Le16(boot + 14), tables = uint32_t(boot[16]);
  const auto sectors = Le32(boot + 32), tableSize = Le32(boot + 36), root = Le32(boot + 44);
  if (boot[510] != 0x55 || boot[511] != 0xaa ||
      (boot[0] != 0xe9 && !(boot[0] == 0xeb && boot[2] == 0x90)) ||
      sector < 512 || sector > 4096 || (sector & (sector - 1)) ||
      !perCluster || perCluster > 128 || (perCluster & (perCluster - 1)) ||
      !reserved || !tables || tables > 2 || !tableSize ||
      Le16(boot + 17) || Le16(boot + 19) || Le16(boot + 22) || Le16(boot + 42))
    return false;
  const uint64_t firstData = reserved + uint64_t(tables) * tableSize;
  if (firstData >= sectors) return false;
  const auto clusters = (sectors - firstData) / perCluster;
  return clusters >= 65525 && clusters + 1 < 0x0ffffff0 && root >= 2 && root < clusters + 2 &&
      uint64_t(tableSize) * sector / 4 >= clusters + 2 &&
      uint32_t(volume.block_size) == sector * perCluster && volume.total_blocks == off_t(clusters);
}

// The FAT module retains the same filesystem name in Haiku releases with
// different conversion code. Do not apply this kernel driver's byte table to
// an unverified release. The caller has already confirmed a FAT32 volume.
bool UsesTestedFatConversion() {
  struct utsname os;
  constexpr char revision[] = "hrev59866+79 ";
  return uname(&os) == 0 && !strcmp(os.sysname, "Haiku") && !strcmp(os.release, "R1~beta6") &&
      !strncmp(os.version, revision, sizeof(revision) - 1);
}

enum class FatEncoding { Unknown, ByteTable, ShiftJis, OutsideBmp };

// r1beta6 FAT: unix2dosfn converts the *whole leaf* to UCS-2 before
// is_unicode_japanese selects one short-name encoder for both base and extension.
FatEncoding NameEncoding(const std::string &name) {
  bool japanese = false, outsideBmp = false;
  for (size_t i = 0; i < name.size();) {
    const auto lead = static_cast<unsigned char>(name[i++]);
    if (lead < 0x80) continue;
    if (lead < 0xc2 || lead > 0xf4) return FatEncoding::Unknown;
    const unsigned count = lead < 0xe0 ? 1 : lead < 0xf0 ? 2 : 3;
    if (count > name.size() - i) return FatEncoding::Unknown;
    uint32_t cp = lead & (0x7f >> (count + 1));
    for (unsigned j = 0; j < count; ++j) {
      const auto byte = static_cast<unsigned char>(name[i++]);
      if ((byte & 0xc0) != 0x80) return FatEncoding::Unknown;
      cp = (cp << 6) | (byte & 0x3f);
    }
    if ((count == 2 && cp < 0x800) || (count == 3 && cp < 0x10000) ||
        (cp >= 0xd800 && cp <= 0xdfff) || cp > 0x10ffff)
      return FatEncoding::Unknown;
    if (cp > 0xffff) outsideBmp = true;
    if ((cp >= 0x3000 && cp <= 0x30ff) || (cp >= 0x3200 && cp <= 0x3400) ||
        (cp >= 0x4e00 && cp <= 0x9fff) || (cp >= 0xf900 && cp <= 0xfaff) ||
        (cp >= 0xfe30 && cp <= 0xfe6f) || (cp >= 0xff00 && cp <= 0xffef))
      japanese = true;
  }
  if (outsideBmp) return FatEncoding::OutsideBmp;
  return japanese ? FatEncoding::ShiftJis : FatEncoding::ByteTable;
}

// Haiku FAT's create, mkdir and rename use is_filename_legal and reject
// reserved *generated short names*. A long name starting with CON, for
// example, can receive CON~1 and must not be rejected by a prefix check.
std::string RejectedNameReason(const std::string &leaf, bool testedConversion) {
  const auto encoding = testedConversion ? NameEncoding(leaf) : FatEncoding::Unknown;
  if (encoding == FatEncoding::OutsideBmp)
    return "the driver cannot encode a character outside the Basic Multilingual Plane";
  for (unsigned char c : leaf) {
    if (c < 32 || (c == 127 && encoding == FatEncoding::ByteTable)) {
      char reason[64];
      snprintf(reason, sizeof(reason), "ASCII control byte 0x%02x is not allowed", unsigned(c));
      return reason;
    }
    // unix2doschr indexes its translation table by UTF-8 byte, not by
    // Unicode scalar. Shift-JIS mode bypasses the table entirely.
    if (encoding == FatEncoding::ByteTable && c >= 0x80 && c <= 0xa0) {
      char reason[80];
      snprintf(reason, sizeof(reason), "the driver's short-name conversion rejects UTF-8 byte 0x%02x", unsigned(c));
      return reason;
    }
    if (strchr("\\:*?\"<>|", c))
      return "character '" + DisplayPathBytes(std::string(1, char(c))) + "' is not allowed";
  }
  if (leaf.find_first_not_of(" .") == leaf.npos)
    return "the name contains only dots and spaces";
  if (leaf.rfind('.') == 0)
    return "a leading dot with no other dot is not allowed";

  // Limit the short-name check to a bare base or an extension that fits
  // unchanged. Do not guess which numbered 8.3 alias the driver will choose.
  const auto dot = leaf.find('.');
  if (dot != leaf.npos) {
    if (leaf.size() == dot + 1 || leaf.size() - dot - 1 > 3) return {};
    for (size_t i = dot + 1; i < leaf.size(); ++i) {
      const auto c = static_cast<unsigned char>(leaf[i]);
      // The confirmed byte table maps high bytes above 0xa0 and these
      // additional printable ASCII bytes to a single non-padding DOS byte.
      if (encoding == FatEncoding::ByteTable && (c > 0xa0 || strchr("!#$%&'()-@`^{}~", c)))
        continue;
      if (!(c >= 'A' && c <= 'Z') && !(c >= 'a' && c <= 'z') &&
          !(c >= '0' && c <= '9') && c != '_') return {};
    }
  }
  auto base = leaf.substr(0, dot);
  if (base.size() != 3 && base.size() != 4) return {};
  for (char &c : base)
    if (c >= 'a' && c <= 'z') c -= 'a' - 'A';
  if (base == "CON" || base == "PRN" || base == "AUX" || base == "NUL" ||
      (base.size() == 4 && (base.compare(0, 3, "COM") == 0 || base.compare(0, 3, "LPT") == 0) &&
       base[3] >= '0' && base[3] <= '9'))
    return "reserved short-name base '" + base + "'";
  return {};
}

using Directory = std::unique_ptr<DIR, decltype(&closedir)>;
using Identity = std::pair<dev_t, ino_t>;
// Only siblings compete for a destination name. A nested map lives just for
// that directory's scan and stores leaves, not paths for the entire tree.
using SiblingNames = std::unordered_map<std::string, std::string>;
struct Scan {
  dev_t volume;
  bool testedConversion;
  const std::function<void()> &checkpoint;
  const Fat32Problem &problem;
  std::vector<Identity> ancestors;

  void ClaimName(SiblingNames &siblings, bool root, const std::string &path,
                 const std::string &target, const std::string &leaf) {
    auto folded = leaf;
    for (char &c : folded)
      if (c >= 'A' && c <= 'Z') c += 'a' - 'A'; // No Unicode or locale inference.
    auto [prior, inserted] = siblings.try_emplace(std::move(folded), root ? path : leaf);
    if (inserted) return;
    const auto firstLeaf = root ? Leaf(prior->second) : prior->second;
    if (leaf == firstLeaf) return; // Exact spellings use the existing selection/conflict rules.
    const auto firstSource = root ? prior->second : path.substr(0, path.size() - leaf.size()) + firstLeaf;
    const auto firstTarget = target.substr(0, target.size() - leaf.size()) + firstLeaf;
    problem(path, target, "incompatible",
            "FAT32 name collision: " + DisplayPathBytes(firstSource) + " → " + DisplayPathBytes(firstTarget) +
            " and " + DisplayPathBytes(path) + " → " + DisplayPathBytes(target) + " differ only by ASCII case at the destination. "
            "Reselect or rename one source, or choose another destination.");
  }

  void Entry(int parent, const std::string &name, const std::string &path,
             const std::string &target, bool checkTarget, SiblingNames &siblings,
             const NodeIdentity *selected = nullptr) {
    checkpoint();
    auto incomplete = [&](const std::string &reason) {
      problem(path, target, "not checked", DisplayPathBytes(path) + ": FAT32 compatibility check incomplete: " + reason +
          ". No files copied; check the source and reselect.");
    };
    struct stat entry;
    if (fstatat(parent, name.c_str(), &entry, AT_SYMLINK_NOFOLLOW)) {
      // A missing selected root remains an ordinary per-entry copy failure.
      if (parent != AT_FDCWD || errno != ENOENT) incomplete(strerror(errno));
      return;
    }
    if (selected && (entry.st_dev != selected->device || entry.st_ino != selected->inode))
      return; // The worker will reject the stale selected identity independently.
    const auto leaf = Leaf(path);
    const auto reason = RejectedNameReason(leaf, testedConversion);
    if (!reason.empty()) {
      problem(path, target, "incompatible", "Haiku FAT32 rejects this name: " + DisplayPathBytes(path) +
              " → " + DisplayPathBytes(target) + ": " + reason +
              ". Rename or reselect the source, or choose another destination.");
    }
    if (!S_ISREG(entry.st_mode) && !S_ISDIR(entry.st_mode)) return; // Check the name, never follow a link.
    if (reason.empty()) ClaimName(siblings, parent == AT_FDCWD, path, target, leaf);
    if (S_ISREG(entry.st_mode)) {
      if (entry.st_size > kFat32FileLimit)
        problem(path, target, "incompatible", Fat32SizeProblem(path, entry.st_size));
      return;
    }
    struct stat destination;
    const bool merge = checkTarget && lstat(target.c_str(), &destination) == 0 &&
        S_ISDIR(destination.st_mode);
    if (merge && destination.st_dev != volume)
      return; // A merge here would write onto a different mounted filesystem.
    const Identity identity{entry.st_dev, entry.st_ino};
    if (ancestors.size() >= 65 || std::find(ancestors.begin(), ancestors.end(), identity) != ancestors.end()) {
      incomplete("repeated or too-deep folder");
      return;
    }
    Descriptor fd{openat(parent, name.c_str(), O_RDONLY | O_NOFOLLOW | O_DIRECTORY | O_CLOEXEC)};
    if (fd.fd < 0) { incomplete(strerror(errno)); return; }
    struct stat opened;
    if (fstat(fd.fd, &opened) || opened.st_dev != entry.st_dev || opened.st_ino != entry.st_ino) {
      incomplete("source folder changed");
      return;
    }
    Directory dir(fdopendir(fd.fd), closedir);
    if (!dir) { incomplete(strerror(errno)); return; }
    fd.fd = -1;
    ancestors.push_back(identity);
    SiblingNames children;
    for (;;) {
      errno = 0;
      const auto *item = readdir(dir.get());
      if (!item && errno) { incomplete(strerror(errno)); break; }
      // Stop even if a changing folder keeps supplying new entries. Also
      // check the final lookup when an opened folder appears empty.
      struct stat after;
      if (fstatat(parent, name.c_str(), &after, AT_SYMLINK_NOFOLLOW) ||
          after.st_dev != entry.st_dev || after.st_ino != entry.st_ino ||
          after.st_ctim.tv_sec != entry.st_ctim.tv_sec || after.st_ctim.tv_nsec != entry.st_ctim.tv_nsec) {
        incomplete("source folder changed");
        break;
      }
      if (!item) break;
      if (!strcmp(item->d_name, ".") || !strcmp(item->d_name, "..")) continue;
      Entry(dirfd(dir.get()), item->d_name, Join(path, item->d_name), Join(target, item->d_name), merge, children);
    }
    ancestors.pop_back();
  }
};
} // namespace

bool ConfirmFat32(const fs_info &volume, const NodeIdentity &backing) {
  if (strcasecmp(volume.fsh_name, "fat") || strncmp(volume.device_name, "/dev/disk/", 10) ||
      backing.device < 0) return false;
  Descriptor disk{open(volume.device_name, O_RDONLY | O_NONBLOCK | O_NOFOLLOW | O_CLOEXEC)};
  struct stat node;
  if (disk.fd < 0 || fstat(disk.fd, &node) || node.st_dev != backing.device || node.st_ino != backing.inode)
    return false;
  uint8_t boot[512];
  ssize_t n;
  do { n = pread(disk.fd, boot, sizeof(boot), 0); } while (n < 0 && errno == EINTR);
  return n == sizeof(boot) && Fat32Geometry(boot, volume);
}

std::string Fat32SizeProblem(const std::string &source, off_t size) {
  return DisplayPathBytes(source) + " (" + std::to_string(size) + " bytes): FAT32 file maximum 4,294,967,295 bytes "
      "(4 GiB minus 1 byte). Reselect without this file or choose another destination.";
}
void CheckFat32CopySelection(const Job &job, dev_t volume, const std::function<void()> &checkpoint,
                             const Fat32Problem &problem) {
  Scan scan{volume, UsesTestedFatConversion(), checkpoint, problem, {}};
  SiblingNames roots;
  for (const auto &source : job.sources) {
    const auto leaf = Leaf(source);
    if (leaf.empty() || leaf == "." || leaf == "..") continue; // Rejected by the local worker.
    const auto frozen = job.expectedSources.find(source);
    scan.Entry(AT_FDCWD, source, source, Join(job.destination, leaf), true, roots,
               frozen == job.expectedSources.end() ? nullptr : &frozen->second);
  }
}
} // namespace Listi
