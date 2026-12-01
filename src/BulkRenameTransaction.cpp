// SPDX-License-Identifier: MIT
#include "BulkRenameInternal.h"
#include "ArchiveJobChecks.h"
#include "DirectoryFinalization.h"
#include "EmptyAttribute.h"
#include "NamedEntry.h"
#include "RecoveryInventory.h"
#include "Sha256.h"
#include <NodeMonitor.h>
#include <algorithm>
#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <iomanip>
#include <memory>
#include <set>
#include <sstream>

namespace Listi {
using namespace BulkRenameInternal;
namespace {
using ArchiveJobChecks::FD;
using ArchiveJobChecks::Require;

struct Cancelled {};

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

void WriteAll(int fd, const char *data, size_t size) {
  while (size) {
    const auto written = write(fd, data, size);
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

// With an output descriptor this streams a copy and fingerprints exactly what
// was read. Verification separately reads the published inode and its attrs.
std::string FileDigest(int file, const struct stat &st, int output = -1,
                       const Hooks *hooks = nullptr) {
  Require(S_ISREG(st.st_mode) && st.st_size >= 0, "The selected file is no longer regular.");
  Sha256 bytes;
  std::vector<char> buffer(65536);
  for (off_t offset = 0; offset < st.st_size;) {
    if (hooks)
      Continue(*hooks);
    const auto count = std::min<off_t>(buffer.size(), st.st_size - offset);
    const auto read = pread(file, buffer.data(), count, offset);
    if (read < 0 && errno == EINTR)
      continue;
    Require(read > 0, "Cannot read all selected file bytes.");
    bytes.Update(buffer.data(), read);
    if (output >= 0)
      WriteAll(output, buffer.data(), read);
    offset += read;
  }
  std::unique_ptr<DIR, decltype(&fs_close_attr_dir)> attrs(fs_fopen_attr_dir(file),
                                                         fs_close_attr_dir);
  Require(bool(attrs), "Cannot open the file's Haiku attributes.");
  std::map<std::string, AttributeDigest> attributeDigests;
  while (true) {
    if (hooks)
      Continue(*hooks);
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
    if (output >= 0 && !attr.size)
      RestoreEmptyAttribute(output, name.c_str(), attr.type);
    Sha256 attribute;
    for (off_t offset = 0; offset < attr.size;) {
      if (hooks)
        Continue(*hooks);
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
  struct stat original{}, staged{}, published{};
  size_t index;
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

void PrepareBatch(const Job &job, const Hooks &hooks, const PinnedDirectory &parent,
                  Result &result, std::vector<RenameRow> &rows) {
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
    const auto current = InspectRenameSource(job, source);
    parent.RequireExactLeaf(before);
    Require(undo ? job.bulkFingerprints.count(source) : stamps.count(source),
            "This rename lacks a validated revision for " + source + ".");
    const auto &stamp = undo ? job.bulkFingerprints.at(source).rootStamp : stamps.at(source);
    Require(Stamp(current) == stamp, "A selected entry changed after preview: " + source);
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
    auto digest = FileDigest(input.n, opened, -1, &hooks);
    if (undo)
      Require(digest == job.bulkFingerprints.at(source).contents,
              "Undo refused because the renamed file or its attributes changed: " + source);
    RenameRow row{source, before, after->second, "original-" + std::to_string(i + 1),
                  std::move(digest), opened, {}, {}, i};
    rows.push_back(std::move(row));
  }
  CheckTargets(preview);
  if (!preview.HasValidChanges()) {
    for (size_t i = 0; i < count; ++i)
      if (!preview.rows[i].error.empty())
        result.outcomes[i].detail = preview.rows[i].error;
    throw std::runtime_error(preview.blocked ? "A destination is occupied or not a unique available name."
                                             : "There are no changed names to apply.");
  }
}

void CheckFilesystem(int vault, const std::vector<RenameRow> &rows) {
  // Check equivalence using this filesystem's actual lookup rules, not a
  // locale-dependent fold. A concurrent insertion in the real directory
  // is still guarded by exclusive publication below.
  Require(!mkdirat(vault, "name-check", 0700), "Cannot reserve a private name-check directory.");
  FD names(openat(vault, "name-check", O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC));
  Require(names.n >= 0, "Cannot open the private name-check directory.");
  for (const auto &row : rows) {
    FD claim(openat(names.n, row.after.c_str(),
                    O_CREAT | O_EXCL | O_WRONLY | O_NOFOLLOW | O_CLOEXEC, 0600));
    Require(claim.n >= 0, "The filesystem cannot reserve the exact name or an equivalent name was already requested: " +
                            row.after);
  }
  // A filesystem may advertise read-only xattrs on a writable volume.
  // Confirm the metadata operations used by the fallback before taking any
  // original. This is a capability probe, not a space or durability promise.
  {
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
  }
  for (const auto &row : rows)
    Require(!unlinkat(names.n, row.after.c_str(), 0), "Cannot clear the private name check.");
  Require(!unlinkat(vault, "name-check", AT_REMOVEDIR), "Cannot retire the private name check.");
}

void Stage(const PinnedDirectory &parent, const PinnedDirectory &vault,
           int manifest, RenameRow &row, EntryOutcome &outcome) {
  parent.Verify();
  vault.Verify("private recovery directory");
  parent.RequireExactLeaf(row.before);
  const auto current = LeafStat(parent.Descriptor(), row.before);
  Require(Stamp(current) == Stamp(row.original), "The selected file changed before capture.");
  Journal(manifest, "staging " + row.slot);
  outcome.status = "capture-unconfirmed";
  outcome.detail = "Inspect both the original name and recovery slot " + row.slot + ".";
  const auto moved = renameat(parent.Descriptor(), row.before.c_str(), vault.Descriptor(),
                             row.slot.c_str());
  if (moved)
    throw std::runtime_error("Cannot capture " + row.before + ": " + strerror(errno));
  row.staged = LeafStat(vault.Descriptor(), row.slot);
  const bool matches = SameNode(row.staged, Identity(row.original)) &&
      row.staged.st_nlink == row.original.st_nlink &&
      EquivalentMetadata(row.staged, row.original);
  if (!matches) {
    outcome.status = "captured-unexpected-entry";
    outcome.detail = "The captured entry did not match. It was retained untouched in " + row.slot + ".";
  } else {
    outcome.status = "retained-in-recovery";
    outcome.detail = "Original retained in " + row.slot + ".";
  }
  Sync(vault.Descriptor(), "captured originals");
  Sync(parent.Descriptor(), "the original file directory");
  Require(matches, outcome.detail);
  Journal(manifest, "staged " + row.slot);
}

void Publish(const PinnedDirectory &parent, const PinnedDirectory &vault,
             int manifest, RenameRow &row, EntryOutcome &outcome) {
  const int dir = parent.Descriptor(), backup = vault.Descriptor();
  parent.Verify();
  vault.Verify("private recovery directory");
  FD input(openat(backup, row.slot.c_str(), O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC));
  const auto original = OpenStat(input.n);
  Require(Stamp(original) == Stamp(row.staged), "The captured file changed before publication.");
  Journal(manifest, "publishing " + row.slot);
  // Once an output is created never write again via its name and never try
  // to delete it on failure. Only the exclusive creator's descriptor is used.
  outcome.status = "publication-unconfirmed";
  outcome.detail = "Inspect the destination and the retained original in " + row.slot + ".";
  const bool linked = !linkat(backup, row.slot.c_str(), dir, row.after.c_str(), 0);
  // Haiku libc maps the BFS driver's B_UNSUPPORTED hard-link response to
  // EPERM. The fallback also claims the name exclusively; it does not relax
  // directory write permissions or use rename over a placeholder.
  if (!linked && errno != EPERM && errno != B_UNSUPPORTED && errno != ENOTSUP &&
      errno != EOPNOTSUPP && errno != ENOSYS) {
    if (errno == EEXIST) {
      outcome.status = "destination-occupied";
      outcome.detail = "The competing entry was not changed; original retained in " + row.slot + ".";
    }
    throw std::runtime_error("Cannot publish without replacing " + row.after + ": " + strerror(errno));
  }
  if (!linked) {
    const auto created = openat(dir, row.after.c_str(),
                               O_CREAT | O_EXCL | O_RDWR | O_NOFOLLOW | O_CLOEXEC, 0600);
    if (created < 0) {
      const int error = errno;
      if (error == EEXIST) {
        outcome.status = "destination-occupied";
        outcome.detail = "The competing entry was not changed; original retained in " + row.slot + ".";
      }
      throw std::runtime_error("Cannot create " + row.after + " exclusively: " + strerror(error));
    }
    FD output(created);
    const auto initial = OpenStat(output.n);
    Journal(manifest, "created " + row.slot + " " + std::to_string(initial.st_dev) +
                          " " + std::to_string(initial.st_ino));
    Require(FileDigest(input.n, original, output.n) == row.digest,
            "The captured file no longer matches its frozen bytes or Haiku attributes.");
    if (initial.st_uid != original.st_uid || initial.st_gid != original.st_gid)
      Require(!fchown(output.n, original.st_uid, original.st_gid), "Cannot preserve file ownership.");
    Require(!fchmod(output.n, original.st_mode & 07777), "Cannot preserve file permissions.");
    Require(_kern_write_stat(output.n, nullptr, false, &original, sizeof(original),
                             B_STAT_MODIFICATION_TIME | B_STAT_CREATION_TIME) == B_OK,
            "Cannot preserve modification and creation dates.");
    const auto completed = OpenStat(output.n);
    Require(completed.st_nlink == 1 && EquivalentMetadata(completed, original) &&
                FileDigest(output.n, completed) == row.digest,
            "Readback differs from the frozen file or its metadata.");
    Sync(output.n, "the renamed file");
    row.published = completed;
  } else {
    const auto completed = OpenStat(input.n);
    Require(SameNode(completed, Identity(original)) && completed.st_nlink == 2 &&
                EquivalentMetadata(completed, original) &&
                FileDigest(input.n, completed) == row.digest,
            "The linked file changed while it was published.");
    Sync(input.n, "the linked file");
    row.staged = completed;
    row.published = completed;
  }
  CheckPublished(parent, row);
  Sync(dir, "the published file directory");
  Journal(manifest, "published " + row.slot + " " + std::to_string(row.published.st_dev) +
                        " " + std::to_string(row.published.st_ino));
  outcome.status = "published";
  outcome.detail = linked ? "Verified original inode." : "Verified bytes, Haiku attributes, permissions, owner and dates in a new inode.";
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
    const auto current = OpenStat(file.n);
    Require(SameNode(current, Identity(row.published)) &&
                EquivalentMetadata(current, row.published) && current.st_nlink == 1 &&
                (row.published.st_nlink == 1 ? Stamp(current) == Stamp(row.published)
                                              : FileDigest(file.n, current) == row.digest) &&
                Stamp(LeafStat(parent.Descriptor(), row.after)) == Stamp(current),
            "The published file changed before Undo could be recorded: " + row.after);
    const auto source = Join(undo.destinationFolder, row.after);
    undo.sources.push_back(source);
    undo.bulkNames.emplace(source, row.before);
    undo.expectedSources.emplace(source, Identity(current));
    undo.bulkFingerprints.emplace(source, BulkRenameGuard{row.digest, Stamp(current)});
  }
  return undo;
}
} // namespace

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
  std::string recovery;
  std::unique_ptr<RecoveryRecord> inventory;
  try {
    Continue(hooks);
    InspectFolder(job);
    PinnedDirectory parent(job.destinationFolder, job.expectedDestination.device,
                           job.expectedDestination.inode, true);
    std::vector<RenameRow> rows;
    PrepareBatch(job, hooks, parent, result, rows);
    Continue(hooks);
    parent.Verify();
    recovery = Join(job.destinationFolder, ".listi-bulk-XXXXXX");
    Require(mkdtemp(recovery.data()) != nullptr, "Cannot create a private bulk rename recovery directory.");
    struct stat directory{};
    Require(!lstat(recovery.c_str(), &directory) && S_ISDIR(directory.st_mode) &&
                directory.st_dev == static_cast<dev_t>(job.expectedDestination.device) &&
                directory.st_uid == geteuid() && !(directory.st_mode & 0077),
            "Cannot verify the newly created private recovery directory.");
    const auto recoveryLeaf = Leaf(recovery);
    Require(SameNode(LeafStat(parent.Descriptor(), recoveryLeaf), Identity(directory)),
            "The selected folder changed before recovery preparation.");
    PinnedDirectory vault(recovery, directory.st_dev, directory.st_ino);
    const auto backup = vault.Descriptor();
    FD manifest(openat(backup, "manifest.txt", O_CREAT | O_EXCL | O_WRONLY | O_NOFOLLOW |
                                             O_APPEND | O_CLOEXEC, 0600));
    Require(manifest.n >= 0, "Cannot prepare the bulk rename manifest.");
    std::string map = "Listi bulk rename recovery v1\nFolder " + EscapedName(job.destinationFolder) +
                      "\nOriginal slot | original name | intended name | device | inode | digest\n";
    for (const auto &row : rows)
      map += row.slot + " " + EscapedName(row.before) + " " + EscapedName(row.after) +
             " " + std::to_string(row.original.st_dev) + " " +
             std::to_string(row.original.st_ino) + " " + row.digest + "\n";
    Journal(manifest.n, map + "\nEvents (last event may be incomplete):");
    CheckFilesystem(backup, rows);
    Sync(backup, "the bulk rename recovery directory");
    Sync(parent.Descriptor(), "the selected folder");
    inventory = std::make_unique<RecoveryRecord>("rename", recovery, directory);

    for (auto &row : rows) {
      if (hooks.progress)
        hooks.progress(row.source, 0);
      Continue(hooks);
      Stage(parent, vault, manifest.n, row, result.outcomes[row.index]);
    }
    for (auto &row : rows) {
      if (hooks.progress)
        hooks.progress(result.outcomes[row.index].destination, 0);
      Continue(hooks);
      Publish(parent, vault, manifest.n, row, result.outcomes[row.index]);
    }
    for (const auto &row : rows)
      CheckPublished(parent, row);
    Sync(parent.Descriptor(), "the completed bulk rename directory");
    Journal(manifest.n, "complete (all destinations verified; private copies may now be retired)");

    // This is the commit point. Never delete a public path. After a fully
    // verified commit, only discard known private entries, preserving any
    // unexpectedly changed recovery content for manual review.
    for (const auto &row : rows) {
      vault.Verify("private recovery directory");
      CheckPublished(parent, row);
      Require(Stamp(LeafStat(backup, row.slot)) == Stamp(row.staged),
              "The recovery slot changed before cleanup: " + row.slot);
      Require(!unlinkat(backup, row.slot.c_str(), 0),
              "Cannot retire a committed private original: " + row.slot);
      result.outcomes[row.index].detail += " Private recovery slot retired.";
    }
    Sync(backup, "private recovery cleanup");
    Journal(manifest.n, "clean (no retained original slots)");
    if (job.action == Action::BulkRename)
      result.bulkRenameUndo = UndoJob(job, rows, parent);
    inventory->Retire();
    inventory.reset();
    for (const auto &row : rows)
      result.completedRoots.emplace_back(row.source, Join(job.destinationFolder, row.after));
    result.completed = int(rows.size());
  } catch (const Cancelled &) {
    result.cancelled = true;
  } catch (const std::exception &failure) {
    result.errors.emplace_back(failure.what());
  }
  const bool potentiallyChanged = std::any_of(result.outcomes.begin(), result.outcomes.end(),
      [](const EntryOutcome &outcome) {
        return outcome.status != "unprocessed" && outcome.status != "unchanged";
      });
  if (inventory && !potentiallyChanged) {
    try {
      inventory->Retire();
    } catch (const std::runtime_error &failure) {
      result.errors.emplace_back(failure.what());
    }
  }
  if (!result.completed && potentiallyChanged) {
    result.bulkRenameUndo.reset();
    result.bulkRenameRecoveryNeeded = true;
    result.errors.push_back("Check original slots and manifest.txt in " + recovery +
                            ". Do not replace any occupied name during recovery.");
    for (auto &outcome : result.outcomes) {
      if (outcome.status == "published")
        outcome.detail += " Publication verified at the time; recheck the current destination before recovery.";
      else if (outcome.status == "unprocessed" && outcome.detail.empty())
        outcome.detail = "No change was attempted for this source.";
    }
  }
  return result;
}
} // namespace Listi
