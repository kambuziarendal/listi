// SPDX-License-Identifier: MIT
#include "BulkRenameInternal.h"
#include "VerifiedBfsBackup.h"
#include "StagingSpace.h"
#include "LocalFileHistory.h"
#include "VirtualFile.h"
#include "ArchiveJobChecks.h"
#include "DirectoryFinalization.h"
#include "EmptyAttribute.h"
#include "DisplayPathBytes.h"
#include "NamedEntry.h"
#include "NamespaceOutcome.h"
#include "RecoveryInventory.h"
#include "Sha256.h"
#include <NodeMonitor.h>
#include <algorithm>
#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <iomanip>
#include <limits>
#include <memory>
#include <set>
#include <sstream>
#include <sys/statvfs.h>

namespace Listi {
using namespace BulkRenameInternal;
namespace {
using ArchiveJobChecks::FD;
using ArchiveJobChecks::Require;

// BNode uses this same syscall for SetCreationTime(). Use the open file,
// not a second lookup of the public name, and retain the full precision.
extern "C" status_t _kern_write_stat(int, const char *, bool,
                                     const struct stat *, size_t, int);

bool SameTime(const timespec &a, const timespec &b) {
  return a.tv_sec == b.tv_sec && a.tv_nsec == b.tv_nsec;
}

bool EquivalentMetadata(const struct stat &a, const struct stat &b) {
  return a.st_mode == b.st_mode && a.st_uid == b.st_uid &&
         a.st_gid == b.st_gid && a.st_size == b.st_size &&
         SameTime(a.st_mtim, b.st_mtim) && SameTime(a.st_crtim, b.st_crtim);
}

NodeIdentity Identity(const struct stat &st) {
  return {int32_t(st.st_dev), int64_t(st.st_ino)};
}

struct stat OpenStat(int fd) {
  struct stat st{};
  Require(fd >= 0 && !fstat(fd, &st), "Cannot open or inspect the selected file.");
  return st;
}

struct stat LeafStat(int parent, const std::string &leaf) {
  struct stat st{};
  Require(!fstatat(parent, leaf.c_str(), &st, AT_SYMLINK_NOFOLLOW),
          "Cannot verify the entry named " + leaf + ".");
  return st;
}

void Continue(const Hooks &hooks) {
  if (hooks.proceed && !hooks.proceed())
    throw Cancelled();
}

void WriteAll(int fd, const char *data, size_t size, bool reserveSpace = false) {
  while (size) {
    const auto written = reserveSpace ? WriteStaging(fd, data, size) : write(fd, data, size);
    if (written < 0 && errno == EINTR)
      continue;
    Require(written > 0, "Cannot finish writing: " + std::string(strerror(errno)));
    data += written;
    size -= size_t(written);
  }
}

void Sync(int fd, const char *description) {
  if (fsync(fd))
    throw std::runtime_error(std::string("Cannot sync ") + description + ": " + strerror(errno));
}

struct AttributeDigest {
  uint32 type;
  off_t size;
  std::string hash;
};

void RecordField(Sha256 &hash, const std::string &field) {
  const auto size = std::to_string(field.size()) + ":";
  hash.Update(size.data(), size.size());
  hash.Update(field.data(), field.size());
}

struct CopySpace {
  uint64_t blockSize;
  uint64_t required = 0;

  void Add(uint64_t size, uint64_t metadata) {
    const auto blocks = size / blockSize + (size % blockSize != 0);
    const auto limit = std::numeric_limits<uint64_t>::max();
    if (blocks > limit - metadata || required > limit - blocks - metadata)
      required = limit;
    else
      required += blocks + metadata;
  }
};

struct DigestControl {
  const Hooks *hooks = nullptr;
  CopySpace *space = nullptr;
  const std::string *progressPath = nullptr;
  bool reserveSpace = false;

  void Poll() const {
    if (hooks)
      Continue(*hooks);
  }
  void Copied(uint64_t bytes) const {
    if (hooks && hooks->progress && progressPath)
      hooks->progress(*progressPath, bytes);
  }
};

// With an output descriptor this streams a copy and fingerprints exactly what
// was read. Verification separately reads the published inode and its attrs.
std::string FileDigest(int file, const struct stat &st, int output = -1,
                       const DigestControl &control = {}) {
  Require(S_ISREG(st.st_mode) && st.st_size >= 0, "The selected file is no longer regular.");
  Sha256 bytes;
  std::vector<char> buffer(65536);
  for (off_t offset = 0; offset < st.st_size;) {
    control.Poll();
    const auto count = std::min<off_t>(buffer.size(), st.st_size - offset);
    const auto read = pread(file, buffer.data(), count, offset);
    if (read < 0 && errno == EINTR)
      continue;
    Require(read > 0, "Cannot read all selected file bytes.");
    bytes.Update(buffer.data(), read);
    if (output >= 0) {
      WriteAll(output, buffer.data(), read, control.reserveSpace);
      control.Copied(read);
    }
    offset += read;
  }
  std::unique_ptr<DIR, decltype(&fs_close_attr_dir)> attrs(fs_fopen_attr_dir(file),
                                                         fs_close_attr_dir);
  Require(bool(attrs), "Cannot open the file's Haiku attributes.");
  std::map<std::string, AttributeDigest> attributeDigests;
  while (true) {
    control.Poll();
    errno = 0;
    const auto *entry = fs_read_attr_dir(attrs.get());
    if (!entry) {
      Require(!errno, "Cannot enumerate all Haiku attributes.");
      break;
    }
    const std::string name(entry->d_name);
    attr_info attr{};
    Require(!fs_stat_attr(file, name.c_str(), &attr) && attr.size >= 0,
            "Cannot inspect Haiku attribute " + name + ".");
    if (control.space)
      control.space->Add(attr.size ? uint64_t(attr.size) : 16 * 1024, 4);
    if (output >= 0 && control.reserveSpace)
      Require(StagingSpaceAvailable(output, attr.size ? uint64_t(attr.size) : 16 * 1024),
              "Cannot reserve space for the backup attribute " + name + ".");
    if (output >= 0 && !attr.size)
      RestoreEmptyAttribute(output, name.c_str(), attr.type);
    Sha256 attribute;
    for (off_t offset = 0; offset < attr.size;) {
      control.Poll();
      const auto count = std::min<off_t>(buffer.size(), attr.size - offset);
      const auto read = fs_read_attr(file, name.c_str(), attr.type, offset,
                                     buffer.data(), count);
      Require(read > 0 && read <= count, "Cannot read all bytes of Haiku attribute " + name + ".");
      attribute.Update(buffer.data(), read);
      if (output >= 0)
        Require(fs_write_attr(output, name.c_str(), attr.type, offset,
                              buffer.data(), read) == read,
                "Cannot preserve Haiku attribute " + name + ".");
      offset += read;
    }
    attributeDigests.emplace(name, AttributeDigest{attr.type, attr.size, attribute.Finish()});
  }
  const auto after = OpenStat(file);
  Require(Stamp(st) == Stamp(after), "The file changed while its bytes or attributes were read.");
  Sha256 digest;
  RecordField(digest, bytes.Finish());
  for (const auto &[name, attr] : attributeDigests) {
    RecordField(digest, name);
    RecordField(digest, std::to_string(attr.type));
    RecordField(digest, std::to_string(attr.size));
    RecordField(digest, attr.hash);
  }
  return digest.Finish();
}

struct RenameRow {
  std::string source, before, after, slot, digest;
  struct stat original{}, staged{}, published{}, restored{};
  size_t index;
  bool captureUncertain = false, captured = false, publicationRisk = false;
  bool slotBlocked = false;
  // Bulk rows share one directory. Ordinary move history may span folders.
  const LocalHistoryRow *history = nullptr;
  const PinnedDirectory &From(const PinnedDirectory &common) const {
    return history ? *history->pins->from : common;
  }
  const PinnedDirectory &To(const PinnedDirectory &common) const {
    return history ? *history->pins->to : common;
  }
};

void Journal(int manifest, const std::string &event) {
  const auto line = event + "\n";
  WriteAll(manifest, line.data(), line.size());
  Sync(manifest, "the bulk rename manifest");
}

std::string EscapedName(const std::string &name) {
  // Filenames can contain newlines and arbitrary bytes. Keep manifest rows
  // on one line and preserve exact bytes for manual recovery.
  std::ostringstream escaped;
  escaped << std::hex << std::setfill('0');
  for (unsigned char letter : name) {
    if (letter < 32 || letter >= 127 || letter == '\\' || letter == '"')
      escaped << "\\x" << std::setw(2) << unsigned(letter);
    else
      escaped << char(letter);
  }
  return '"' + escaped.str() + '"';
}

void CheckPublished(const PinnedDirectory &parent, const RenameRow &row) {
  parent.Verify();
  parent.RequireExactLeaf(row.after);
  Require(Stamp(LeafStat(parent.Descriptor(), row.after)) == Stamp(row.published),
          "The published entry changed or was replaced: " + row.after);
}

// File stamps cover the embedded tags and Tracker attributes, but accepting a
// different private Listi match does not modify the file. Re-render the name.
void CheckMusicName(const Job &job, const std::string &source,
                    const struct stat &st, const std::string &after) {
  if (job.bulkMusicTemplate)
    Require(MusicName(source, st, *job.bulkMusicTemplate) == after,
            "Music metadata changed after preview. Reopen the preview: " + source);
}

void PrepareBatch(const Job &job, const Hooks &hooks, const PinnedDirectory &parent,
                  Result &result, std::vector<RenameRow> &rows, CopySpace &space) {
  const auto count = job.sources.size();
  const bool undo = job.action == Action::UndoBulkRename;
  const auto &stamps = job.bulkSourceStamps;
  Require(count && (undo || count >= 2) && job.bulkNames.size() == count &&
              job.expectedSources.size() == count &&
              (undo ? job.bulkFingerprints.size() == count : stamps.size() == count),
          "This rename lacks a complete validated preview. Open a new bulk rename preview.");

  BulkRenamePreview preview;
  preview.job = job;
  std::set<std::string> sources;
  for (size_t i = 0; i < count; ++i) {
    Continue(hooks);
    const auto &source = job.sources[i];
    const auto before = Leaf(source);
    const auto after = job.bulkNames.find(source);
    Require(sources.insert(source).second && after != job.bulkNames.end(),
            "This rename contains an invalid or repeated source.");
    ValidateEntryLeaf(before);
    ValidateEntryLeaf(after->second);
    Require(undo ? job.bulkFingerprints.count(source) : stamps.count(source),
            "This rename lacks a validated revision for " + source + ".");
    const auto &stamp = undo ? job.bulkFingerprints.at(source).rootStamp : stamps.at(source);
    struct stat current{};
    try {
      current = InspectRenameSource(job, source);
      parent.RequireExactLeaf(before);
      Require(Stamp(current) == stamp, "A selected entry changed after preview: " + source);
    } catch (const std::runtime_error &failure) {
      result.bulkRenameRejectedSource = source;
      result.outcomes[i].detail = failure.what();
      throw;
    }
    CheckMusicName(job, source, current, after->second);
    preview.rows.push_back({before, after->second, ""});
    if (before == after->second) {
      result.outcomes[i].status = "unchanged";
      continue;
    }
    RequireRegular(current, job);
    FD input(openat(parent.Descriptor(), before.c_str(),
                    O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC));
    const auto opened = OpenStat(input.n);
    Require(Stamp(opened) == stamp, "A selected entry changed before preparation: " + source);
    space.Add(uint64_t(opened.st_size), 12);
    auto digest = FileDigest(input.n, opened, -1, {&hooks, &space});
    if (undo)
      Require(digest == job.bulkFingerprints.at(source).contents,
              "Undo refused because the renamed file or its attributes changed: " + source);
    RenameRow row{source, before, after->second, "original-" + std::to_string(i + 1),
                  std::move(digest), opened, {}, {}, {}, i};
    rows.push_back(std::move(row));
  }
  CheckTargets(preview);
  if (!preview.HasValidChanges()) {
    // This is still read-only preparation. A later zero-completion result can
    // mean that originals were captured or restoration was incomplete.
    result.bulkRenameTargetsRejected = job.action == Action::BulkRename && preview.blocked != 0;
    for (size_t i = 0; i < count; ++i)
      if (!preview.rows[i].error.empty()) {
        const auto &row = preview.rows[i];
        result.outcomes[i].detail = row.error;
        if (preview.blocked == 1) {
          result.bulkRenameRejectedSource = job.sources[i];
          throw std::runtime_error("Destination " + DisplayPathBytes(row.after) + ": " + row.error);
        }
      }
    throw std::runtime_error(preview.blocked ? "A destination is occupied or not a unique available name."
                                             : "There are no changed names to apply.");
  }
}

// Validate all items and both public names before taking the first original.
// Stage and Publish recheck the individual pinned parents at the point of use.
void PrepareHistory(const Job &job, const Hooks &hooks,
                    std::vector<RenameRow> &rows, CopySpace &space) {
  std::set<std::string> sources, targets;
  for (const auto &entry : job.localHistory->rows) {
    Continue(hooks);
    Require(entry.pins && entry.pins->file && entry.pins->from && entry.pins->to &&
            sources.insert(entry.source).second && targets.insert(entry.target).second,
            "File history contains an incomplete or repeated item.");
    auto &from = *entry.pins->from;
    auto &to = *entry.pins->to;
    from.Verify("original directory");
    to.Verify("return directory");
    const auto before = Leaf(entry.source), after = Leaf(entry.target);
    ValidateEntryLeaf(before);
    ValidateEntryLeaf(after);
    from.RequireExactLeaf(before);
    const auto named = LeafStat(from.Descriptor(), before);
    const auto opened = OpenStat(entry.pins->file->n);
    Require(SameNode(named, entry.sourceIdentity) && Stamp(named) == entry.guard.rootStamp &&
            Stamp(opened) == entry.guard.rootStamp,
            "File history refused: the selected file changed or was replaced: " + entry.source);
    struct stat occupied{};
    Require(fstatat(to.Descriptor(), after.c_str(), &occupied, AT_SYMLINK_NOFOLLOW) < 0 &&
                errno == ENOENT,
            "File history refused: the destination is occupied or unavailable: " + entry.target);
    space.Add(uint64_t(opened.st_size), 12);
    // Ordinary forward renames never read payloads or enumerate attributes.
    // A live descriptor binds that inode; the unchanged stamp around this
    // first digest binds the replay. Later directions also require the digest.
    auto digest = FileDigest(entry.pins->file->n, opened, -1, {&hooks, &space});
    Require(entry.guard.contents.empty() || digest == entry.guard.contents,
            "File history refused: file contents or attributes changed: " + entry.source);
    const auto index = rows.size();
    RenameRow row{entry.source, before, after, "original-" + std::to_string(index + 1),
                  std::move(digest), opened, {}, {}, {}, index};
    row.history = &entry;
    rows.push_back(std::move(row));
  }
}

bool LinkUnsupported(int error) {
  // Haiku libc maps the BFS driver's B_UNSUPPORTED to EPERM.
  return error == EPERM || error == B_UNSUPPORTED || error == ENOTSUP ||
         error == EOPNOTSUPP || error == ENOSYS;
}

void RemoveOwned(int directory, const std::string &leaf, const NodeIdentity &identity,
                 int flags = 0) {
  Require(SameNode(LeafStat(directory, leaf), identity) &&
              !unlinkat(directory, leaf.c_str(), flags),
          "Cannot retire the owned recovery entry " + leaf + ".");
}

struct statvfs VolumeSpace(int directory) {
  struct statvfs volume{};
  Require(!fstatvfs(directory, &volume) && volume.f_frsize,
          "Cannot inspect free space on the selected volume.");
  return volume;
}

void CheckFilesystem(int vault, const std::vector<RenameRow> &rows,
                     const CopySpace &space) {
  // Probe equivalent names with this filesystem's own lookup rules. Any
  // concurrent insertion in the real directory is guarded by O_EXCL/linkat.
  Require(!mkdirat(vault, "name-check", 0700), "Cannot reserve a private name-check directory.");
  FD names(openat(vault, "name-check", O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC));
  const auto directory = OpenStat(names.n);
  std::vector<std::pair<std::string, NodeIdentity>> claims;
  const auto clean = [&] {
    for (const auto &[name, identity] : claims)
      RemoveOwned(names.n, name, identity);
    RemoveOwned(vault, "name-check", Identity(directory), AT_REMOVEDIR);
  };
  try {
    for (const auto &row : rows) {
      FD claim(openat(names.n, row.after.c_str(),
                      O_CREAT | O_EXCL | O_WRONLY | O_NOFOLLOW | O_CLOEXEC, 0600));
      Require(claim.n >= 0, "The filesystem cannot reserve the exact name or an equivalent name was already requested: " +
                              row.after);
      claims.emplace_back(row.after, Identity(OpenStat(claim.n)));
    }

    // A writable filesystem may expose only read-only attributes. Probe
    // the fallback metadata operations before taking an original.
    FD probe(openat(names.n, rows.front().after.c_str(), O_RDWR | O_NOFOLLOW | O_CLOEXEC));
    Require(probe.n >= 0, "Cannot open the private metadata probe.");
    constexpr char marker[] = "Listi";
    const auto &original = rows.front().original;
    Require(fs_write_attr(probe.n, "listi:probe", B_STRING_TYPE, 0, marker,
                          sizeof(marker)) == sizeof(marker) &&
                _kern_write_stat(probe.n, nullptr, false, &original, sizeof(original),
                                 B_STAT_MODIFICATION_TIME | B_STAT_CREATION_TIME) == B_OK,
            "This volume cannot write Haiku attributes or preserve file dates.");
    const auto dates = OpenStat(probe.n);
    Require(SameTime(dates.st_mtim, original.st_mtim) &&
                SameTime(dates.st_crtim, original.st_crtim),
            "This volume cannot preserve exact modification and creation dates.");

    if (linkat(names.n, rows.front().after.c_str(), vault, "link-check", 0) == 0) {
      RemoveOwned(vault, "link-check", Identity(dates));
    } else {
      const int error = errno;
      Require(LinkUnsupported(error), "Cannot test safe publication on this volume: " +
                                         std::string(strerror(error)));
      const auto volume = VolumeSpace(vault);
      Require(volume.f_bavail >= space.required,
              "Not enough free space to rename these files without overwriting anything.");
    }
  } catch (...) {
    clean();
    throw;
  }
  clean();
}

void Stage(const PinnedDirectory &parent, const PinnedDirectory &vault,
           int manifest, RenameRow &row, EntryOutcome &outcome) {
  parent.Verify();
  vault.Verify("private recovery directory");
  parent.RequireExactLeaf(row.before);
  const auto current = LeafStat(parent.Descriptor(), row.before);
  Require(Stamp(current) == Stamp(row.original), "The selected file changed before capture.");
  // A private directory does not guarantee that this slot is still vacant.
  // This detects existing entries, not a concurrent insertion after the check.
  struct stat occupied{};
  if (fstatat(vault.Descriptor(), row.slot.c_str(), &occupied, AT_SYMLINK_NOFOLLOW) == 0 ||
      errno != ENOENT) {
    row.slotBlocked = true;
    outcome.detail = "Recovery slot occupied or unavailable: " + row.slot;
    throw std::runtime_error(outcome.detail);
  }
  Journal(manifest, "staging " + row.slot);
  outcome.status = "capture-unconfirmed";
  outcome.detail = "Inspect both the original name and recovery slot " + row.slot + ".";
  row.captureUncertain = true;
  if (renameat(parent.Descriptor(), row.before.c_str(), vault.Descriptor(), row.slot.c_str())) {
    const int error = errno;
    row.captureUncertain = NamespaceOutcomeUncertain(error);
    if (!row.captureUncertain) {
      outcome.status = "unprocessed";
      outcome.detail = "The original was not moved.";
    }
    throw std::runtime_error("Cannot capture " + row.before + ": " + strerror(error));
  }
  row.staged = LeafStat(vault.Descriptor(), row.slot);
  const bool matches = SameNode(row.staged, Identity(row.original)) &&
      row.staged.st_nlink == row.original.st_nlink &&
      EquivalentMetadata(row.staged, row.original);
  if (!matches) {
    outcome.status = "captured-unexpected-entry";
    outcome.detail = "The captured entry did not match. It was retained untouched in " + row.slot + ".";
  } else {
    row.captured = true;
    row.captureUncertain = false;
    outcome.status = "retained-in-recovery";
    outcome.detail = "Original retained in " + row.slot + ".";
  }
  Sync(vault.Descriptor(), "captured originals");
  Sync(parent.Descriptor(), "the original file directory");
  Require(matches, outcome.detail);
  Journal(manifest, "staged " + row.slot);
}

struct stat CopyFile(int input, const struct stat &original, int output,
                     const std::string &digest, const DigestControl &control = {}) {
  const auto initial = OpenStat(output);
  Require(FileDigest(input, original, output, control) == digest,
          "The captured file no longer matches its frozen bytes or Haiku attributes.");
  if (initial.st_uid != original.st_uid || initial.st_gid != original.st_gid)
    Require(!fchown(output, original.st_uid, original.st_gid), "Cannot preserve file ownership.");
  Require(!fchmod(output, original.st_mode & 07777), "Cannot preserve file permissions.");
  Require(_kern_write_stat(output, nullptr, false, &original, sizeof(original),
                           B_STAT_MODIFICATION_TIME | B_STAT_CREATION_TIME) == B_OK,
          "Cannot preserve modification and creation dates.");
  const auto completed = OpenStat(output);
  Require(completed.st_nlink == 1 && EquivalentMetadata(completed, original) &&
              FileDigest(output, completed, -1, {control.hooks}) == digest,
          "Readback differs from the frozen file or its metadata.");
  Sync(output, "the completed file");
  return completed;
}

void Publish(const PinnedDirectory &parent, const PinnedDirectory &vault,
             int manifest, RenameRow &row, EntryOutcome &outcome, const Hooks &hooks) {
  const int dir = parent.Descriptor(), backup = vault.Descriptor();
  parent.Verify();
  vault.Verify("private recovery directory");
  FD input(openat(backup, row.slot.c_str(), O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC));
  const auto original = OpenStat(input.n);
  Require(Stamp(original) == Stamp(row.staged), "The captured file changed before publication.");
  Journal(manifest, "publishing " + row.slot);
  // Publish/restore are never allowed to overwrite a public name. The
  // optional fallback writes only through its exclusively-created descriptor.
  outcome.status = "publication-unconfirmed";
  outcome.detail = "Inspect the destination and the retained original in " + row.slot + ".";
  const bool linked = !linkat(backup, row.slot.c_str(), dir, row.after.c_str(), 0);
  if (!linked && !LinkUnsupported(errno)) {
    const int error = errno;
    row.publicationRisk = NamespaceOutcomeUncertain(error);
    if (error == EEXIST) {
      outcome.status = "destination-occupied";
      outcome.detail = "The competing destination was not changed.";
    }
    throw std::runtime_error("Cannot publish without replacing " + row.after + ": " + strerror(error));
  }
  if (!linked) {
    FD output(openat(dir, row.after.c_str(), O_CREAT | O_EXCL | O_RDWR |
                                            O_NOFOLLOW | O_CLOEXEC, 0600));
    if (output.n < 0) {
      const int error = errno;
      row.publicationRisk = NamespaceOutcomeUncertain(error);
      // ENOSPC at open is an ordinary refusal before a file descriptor was
      // returned; recheck the name to distinguish a possible side effect.
      struct stat exists{};
      if (error == ENOSPC)
        row.publicationRisk = !fstatat(dir, row.after.c_str(), &exists, AT_SYMLINK_NOFOLLOW) ||
                              errno != ENOENT;
      if (error == EEXIST) {
        outcome.status = "destination-occupied";
        outcome.detail = "The competing destination was not changed.";
      }
      throw std::runtime_error("Cannot create " + row.after + " exclusively: " + strerror(error));
    }
    row.publicationRisk = true;
    const auto initial = OpenStat(output.n);
    Journal(manifest, "created " + row.slot + " " + std::to_string(initial.st_dev) +
                          " " + std::to_string(initial.st_ino));
    if (hooks.fileSize)
      hooks.fileSize(outcome.destination, uint64_t(original.st_size));
    row.published = CopyFile(input.n, original, output.n, row.digest,
                             {&hooks, nullptr, &outcome.destination});
  } else {
    row.publicationRisk = true;
    const auto completed = OpenStat(input.n);
    Require(SameNode(completed, Identity(original)) && completed.st_nlink == 2 &&
                EquivalentMetadata(completed, original),
            "The linked file changed while it was published.");
    row.staged = completed; // Link creation may change the private slot's ctime.
    Require(FileDigest(input.n, completed, -1, {&hooks}) == row.digest,
            "The linked bytes or Haiku attributes changed.");
    Sync(input.n, "the linked file");
    row.published = completed;
  }
  CheckPublished(parent, row);
  Sync(dir, "the published file directory");
  Journal(manifest, "published " + row.slot + " " + std::to_string(row.published.st_dev) +
                        " " + std::to_string(row.published.st_ino));
  outcome.status = "published";
  outcome.detail = linked ? "Verified original inode." : "Verified bytes, Haiku attributes, permissions, owner and dates in a new inode.";
}

void Restore(const PinnedDirectory &parent, const PinnedDirectory &vault,
             RenameRow &row, EntryOutcome &outcome) {
  const int dir = parent.Descriptor(), backup = vault.Descriptor();
  parent.Verify();
  vault.Verify("private recovery directory");
  FD input(openat(backup, row.slot.c_str(), O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC));
  const auto original = OpenStat(input.n);
  Require(Stamp(original) == Stamp(row.staged) && FileDigest(input.n, original) == row.digest,
          "The recovery slot changed; original name was not reclaimed.");
  struct stat restored{};
  if (!linkat(backup, row.slot.c_str(), dir, row.before.c_str(), 0)) {
    restored = OpenStat(input.n);
    Require(SameNode(restored, Identity(original)) &&
                EquivalentMetadata(restored, original) &&
                original.st_nlink + 1 == restored.st_nlink,
            "Cannot verify the restored hard link.");
    row.staged = restored;
    Sync(input.n, "the restored original");
  } else {
    const int error = errno;
    Require(LinkUnsupported(error),
            "Original name could not be reclaimed without replacement: " + std::string(strerror(error)));
    FD output(openat(dir, row.before.c_str(), O_CREAT | O_EXCL | O_RDWR |
                                              O_NOFOLLOW | O_CLOEXEC, 0600));
    if (output.n < 0)
      throw std::runtime_error("Original name could not be reclaimed without replacement: " +
                                std::string(strerror(errno)));
    restored = CopyFile(input.n, original, output.n, row.digest);
  }
  parent.RequireExactLeaf(row.before);
  Require(Stamp(LeafStat(dir, row.before)) == Stamp(restored), "The restored original was replaced.");
  Sync(dir, "the original file directory");
  row.restored = restored;
  row.captured = false;
  outcome.detail += " Original restored to " + row.before + ".";
  if (!row.publicationRisk)
    outcome.status = "restored";
}

struct stat PublishedRevision(const PinnedDirectory &parent, const RenameRow &row, int file) {
  const auto current = OpenStat(file);
  Require(SameNode(current, Identity(row.published)) &&
              EquivalentMetadata(current, row.published) && current.st_nlink == 1 &&
              (row.published.st_nlink == 1 ? Stamp(current) == Stamp(row.published)
                                            : FileDigest(file, current) == row.digest) &&
              Stamp(LeafStat(parent.Descriptor(), row.after)) == Stamp(current),
          "The published file changed before Undo could be recorded: " + row.after);
  return current;
}

Job UndoJob(const Job &job, const std::vector<RenameRow> &rows,
            const PinnedDirectory &parent) {
  Job undo;
  undo.action = Action::UndoBulkRename;
  undo.destinationFolder = job.destinationFolder;
  undo.expectedDestination = job.expectedDestination;
  for (const auto &row : rows) {
    parent.Verify();
    FD file(openat(parent.Descriptor(), row.after.c_str(),
                   O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC));
    const auto current = PublishedRevision(parent, row, file.n);
    const auto source = Join(undo.destinationFolder, row.after);
    undo.sources.push_back(source);
    undo.bulkNames.emplace(source, row.before);
    undo.expectedSources.emplace(source, Identity(current));
    undo.bulkFingerprints.emplace(source, BulkRenameGuard{row.digest, Stamp(current)});
  }
  return undo;
}
std::shared_ptr<LocalHistoryStep> InvertFileHistory(const std::vector<RenameRow> &rows) {
  auto next = std::make_shared<LocalHistoryStep>();
  for (const auto &row : rows) {
    const auto &previous = *row.history;
    auto pins = std::make_shared<LocalHistoryPins>(*previous.pins);
    std::swap(pins->from, pins->to);
    pins->from->Verify();
    pins->file = std::make_shared<FD>(openat(pins->from->Descriptor(), row.after.c_str(),
                                     O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC));
    const auto st = PublishedRevision(*pins->from, row, pins->file->n);
    next->rows.push_back({previous.target, previous.source, previous.guard.rootStamp,
                          Identity(st), previous.targetParent, previous.sourceParent,
                          {row.digest, Stamp(st)}, std::move(pins)});
  }
  return next;
}

void WriteManifest(int manifest, const Job &job, const std::vector<RenameRow> &rows) {
  std::string map = "Listi bulk rename recovery v1\nFolder " + EscapedName(job.destinationFolder) +
                    "\nOriginal slot | original name | intended name | device | inode | digest\n";
  for (const auto &row : rows)
    map += row.slot + " " + EscapedName(row.history ? row.source : row.before) + " " +
           EscapedName(row.history ? row.history->target : row.after) +
           " " + std::to_string(row.original.st_dev) + " " +
           std::to_string(row.original.st_ino) + " " + row.digest + "\n";
  Journal(manifest, map + "\nEvents (last event may be incomplete):");
}

void RemoveVault(const PinnedDirectory &parent, const PinnedDirectory &vault,
                 const std::string &leaf, int manifest) {
  vault.Verify("private recovery directory");
  parent.Verify();
  if (manifest >= 0)
    RemoveOwned(vault.Descriptor(), "manifest.txt", Identity(OpenStat(manifest)));
  // There is no conditional rmdir in Haiku. This unique, owned directory
  // is rechecked by identity and rmdir will refuse any non-empty directory.
  RemoveOwned(parent.Descriptor(), leaf, Identity(OpenStat(vault.Descriptor())), AT_REMOVEDIR);
  Sync(parent.Descriptor(), "the cleaned file directory");
}

bool RestoreBatch(const PinnedDirectory &parent, const PinnedDirectory &vault,
                  std::vector<RenameRow> &rows, Result &result) {
  bool unresolved = false;
  for (auto &row : rows) {
    auto &outcome = result.outcomes[row.index];
    if (row.captured && !row.captureUncertain) {
      try {
        Restore(row.From(parent), vault, row, outcome);
      } catch (const std::exception &failure) {
        outcome.detail += " Original slot retained; restoration could not be verified: " +
                          std::string(failure.what());
      }
    }
    unresolved = unresolved || row.slotBlocked || row.captured || row.captureUncertain || row.publicationRisk;
  }
  return !unresolved;
}

void DiscardOriginalSlots(const PinnedDirectory &parent, const PinnedDirectory &vault,
                          const std::vector<RenameRow> &rows, bool committed) {
  for (const auto &row : rows) {
    if (!committed && !row.restored.st_ino)
      continue;
    vault.Verify("private recovery directory");
    if (committed) {
      CheckPublished(row.To(parent), row);
    } else {
      const auto &from = row.From(parent);
      from.Verify();
      from.RequireExactLeaf(row.before);
      Require(Stamp(LeafStat(from.Descriptor(), row.before)) == Stamp(row.restored),
              "The restored name changed before cleanup: " + row.before);
    }
    const auto current = LeafStat(vault.Descriptor(), row.slot);
    Require(Stamp(current) == Stamp(row.staged),
            "The original recovery slot changed before cleanup: " + row.slot);
    RemoveOwned(vault.Descriptor(), row.slot, Identity(current));
  }
  Sync(vault.Descriptor(), "private recovery cleanup");
}

void RecordFailure(Result &result) {
  try {
    throw;
  } catch (const Cancelled &) {
    result.cancelled = true;
  } catch (const std::exception &failure) {
    result.errors.emplace_back(failure.what());
  }
}

void Execute(const Job &job, const Hooks &hooks, Result &result) {
  Continue(hooks);
  if (!job.localHistory)
    InspectFolder(job);
  const auto &folder = job.localHistory
      ? ParentLocation(job.localHistory->rows.front().source) : job.destinationFolder;
  const auto parentNode = job.localHistory
      ? job.localHistory->rows.front().sourceParent : job.expectedDestination;
  PinnedDirectory parent(folder, parentNode.device, parentNode.inode, true);
  std::vector<RenameRow> rows;
  CopySpace space{VolumeSpace(parent.Descriptor()).f_frsize};
  if (job.localHistory)
    PrepareHistory(job, hooks, rows, space);
  else
    PrepareBatch(job, hooks, parent, result, rows, space);
  Continue(hooks);
  parent.Verify();

  auto recovery = Join(folder, ".listi-bulk-XXXXXX");
  Require(mkdtemp(recovery.data()) != nullptr, "Cannot create a private bulk rename recovery directory.");
  const auto recoveryLeaf = Leaf(recovery);
  struct stat directory{};
  Require(!lstat(recovery.c_str(), &directory) && S_ISDIR(directory.st_mode) &&
              directory.st_dev == static_cast<dev_t>(parentNode.device) &&
              directory.st_uid == geteuid() && !(directory.st_mode & 0077),
          "Cannot verify the newly created private recovery directory: " + recovery);
  Require(SameNode(LeafStat(parent.Descriptor(), recoveryLeaf), Identity(directory)),
          "The selected folder changed before recovery preparation: " + recovery);
  PinnedDirectory vault(recovery, directory.st_dev, directory.st_ino);
  const auto backup = vault.Descriptor();

  FD manifest(openat(backup, "manifest.txt", O_CREAT | O_EXCL | O_WRONLY | O_NOFOLLOW |
                                           O_APPEND | O_CLOEXEC, 0600));
  std::unique_ptr<RecoveryRecord> inventory;
  bool committed = false;
  try {
    Require(manifest.n >= 0, "Cannot prepare the bulk rename manifest.");
    WriteManifest(manifest.n, job, rows);
    // Ordinary history is restricted to boot BFS; identical leaves in different
    // folders are valid. Its actual (parent, leaf) pairs were checked above.
    if (job.localHistory)
      CheckFilesystem(backup, {rows.front()}, space);
    else
      CheckFilesystem(backup, rows, space);
    Sync(backup, "the bulk rename recovery directory");
    Sync(parent.Descriptor(), "the selected folder");
    Continue(hooks);
    inventory = std::make_unique<RecoveryRecord>("rename", recovery, directory);

    for (auto &row : rows) {
      if (hooks.progress)
        hooks.progress(row.source, 0);
      Continue(hooks);
      CheckMusicName(job, row.source, row.original, row.after);
      Stage(row.From(parent), vault, manifest.n, row, result.outcomes[row.index]);
    }
    for (auto &row : rows) {
      if (hooks.progress)
        hooks.progress(result.outcomes[row.index].destination, 0);
      Continue(hooks);
      Publish(row.To(parent), vault, manifest.n, row, result.outcomes[row.index], hooks);
    }
    for (const auto &row : rows)
      CheckPublished(row.To(parent), row);
    Sync(parent.Descriptor(), "the completed bulk rename directory");
    Journal(manifest.n, "complete (all destinations verified; private copies may now be retired)");
    committed = true;
  } catch (...) {
    RecordFailure(result);
  }

  // Do not rely on additional journal writes after failure or cancellation.
  // The durable intent still identifies the backups if this recovery itself
  // is interrupted. Leave every possibly created public target alone.
  result.localHistoryConsumed = std::any_of(rows.begin(), rows.end(), [](const RenameRow &row) {
    return row.captured || row.captureUncertain || row.publicationRisk;
  });
  const bool safeToClean = committed || RestoreBatch(parent, vault, rows, result);
  if (safeToClean) {
    try {
      DiscardOriginalSlots(parent, vault, rows, committed);
      if (committed) {
        if (job.localHistory) {
          if (hooks.captureFileHistory)
            result.localHistoryUndo = InvertFileHistory(rows);
        } else if (job.action == Action::BulkRename || hooks.captureFileHistory) {
          result.bulkRenameUndo = UndoJob(job, rows, parent);
        }
      }
      RemoveVault(parent, vault, recoveryLeaf, manifest.n);
      if (inventory)
        inventory->Retire();
      if (committed) {
        for (const auto &row : rows)
          result.completedRoots.emplace_back(row.source, result.outcomes[row.index].destination);
        result.completed = int(rows.size());
      }
      return;
    } catch (...) {
      RecordFailure(result);
    }
  }
  result.bulkRenameUndo.reset();
  result.localHistoryUndo.reset();
  result.bulkRenameRecoveryNeeded = true;
  result.errors.push_back("Check original slots and manifest.txt in " + recovery +
                          " if present. Do not replace any occupied name during recovery.");
  for (auto &outcome : result.outcomes) {
    if (outcome.status == "published")
      outcome.detail += " Publication verified at the time; recheck the current destination before recovery.";
    else if (outcome.status == "unprocessed" && outcome.detail.empty())
      outcome.detail = "No change was attempted for this source.";
  }
}
} // namespace

struct stat CloneVerifiedBfsFile(int input, const struct stat &selected, int output,
                                 const Hooks &hooks) {
  const auto sample = ReadStagingSpace(output);
  Require(bool(sample), "Cannot inspect free space for the backup.");
  CopySpace space{sample->blockSize};
  space.Add(uint64_t(selected.st_size), 12);
  const auto digest = FileDigest(input, selected, -1, {&hooks, &space});
  Require(space.required <= std::numeric_limits<uint64_t>::max() / sample->blockSize &&
              StagingSpaceAvailable(output, space.required * sample->blockSize),
          "Not enough space for the backup. The destination was not replaced.");
  return CopyFile(input, selected, output, digest, {&hooks, nullptr, nullptr, true});
}

Result RunFileHistory(const Job &job, const Hooks &hooks) {
  Result result;
  try {
    Require(job.localHistory && !job.localHistory->rows.empty() &&
            (job.action == Action::Rename || job.action == Action::Move),
            "This file history step is incomplete.");
    for (const auto &entry : job.localHistory->rows)
      result.outcomes.push_back({entry.source, entry.target, "unprocessed", {}});
    Execute(job, hooks, result);
  } catch (...) {
    RecordFailure(result);
  }
  return result;
}

std::string BulkRenameRecoverySummary(const Result &result) {
  if (!result.bulkRenameRecoveryNeeded)
    return {};
  // Count terminal destination evidence, not captures, restored source names
  // or the transaction-level completed count. A published name is historical:
  // the existing recovery details still ask the user to check its current state.
  size_t published = 0, unconfirmed = 0;
  for (const auto &row : result.outcomes) {
    if (row.status == "published")
      ++published;
    else if (row.status == "publication-unconfirmed")
      ++unconfirmed;
  }
  std::string summary = "batch incomplete; ";
  if (published)
    summary += std::to_string(published) +
        (published == 1 ? " destination published" : " destinations published");
  if (unconfirmed) {
    if (published) summary += ", ";
    summary += std::to_string(unconfirmed) +
        (unconfirmed == 1 ? " publication unconfirmed" : " publications unconfirmed");
  }
  if (!published && !unconfirmed)
    summary += "no confirmed publication";
  return summary;
}

Result RunBulkRename(const Job &job, const Hooks &hooks) {
  Result result;
  for (const auto &source : job.sources) {
    const auto target = job.bulkNames.find(source);
    EntryOutcome outcome;
    outcome.source = source;
    if (target != job.bulkNames.end())
      outcome.destination = Join(job.destinationFolder, target->second);
    outcome.status = "unprocessed";
    result.outcomes.push_back(std::move(outcome));
  }
  try {
    Execute(job, hooks, result);
  } catch (...) {
    RecordFailure(result);
  }
  return result;
}
} // namespace Listi
