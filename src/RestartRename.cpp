// SPDX-License-Identifier: MIT
#include "RestartRename.h"
#include "BulkRenameInternal.h"
#include "LocalFileHistory.h"
#include "MessageStore.h"
#include "NamedEntry.h"
#include "Sha256.h"
#include "StoredFields.h"
#include "VirtualFile.h"
#include <OS.h>
#include <fcntl.h>
#include <fs_info.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>
#include <cstring>
#include <set>

namespace Listi {
namespace {
int64 Boot() {
  system_info info{};
  return get_system_info(&info) == B_OK ? info.boot_time : 0;
}
bool BootBfs(int32 device) {
  fs_info volume{};
  return device >= 0 && device == dev_for_path("/boot") && !fs_stat_dev(device, &volume) &&
      !strcmp(volume.fsh_name, "bfs") &&
      !(volume.flags & (B_FS_IS_REMOVABLE | B_FS_IS_SHARED | B_FS_IS_READONLY));
}
bool Private(const struct stat &st) {
  return S_ISREG(st.st_mode) && st.st_uid == geteuid() && st.st_nlink == 1 && !(st.st_mode & 0077);
}
std::string Digest(const void *p, size_t size) {
  Sha256 digest;
  digest.Update(p, size);
  return digest.Finish();
}
BMessage EncodeFileHistory(const Job &job, int64 boot) {
  BMessage data('rfu1');
  CheckStoredField(data.AddInt64("boot", boot));
  CheckStoredField(data.AddInt32("action", static_cast<int32>(job.action)));
  for (const auto &row : job.localHistory->rows) {
    BMessage entry;
    CheckStoredField(entry.AddString("source", row.source.c_str()));
    CheckStoredField(entry.AddString("target", row.target.c_str()));
    CheckStoredField(entry.AddString("stamp", row.priorStamp.c_str()));
    CheckStoredField(entry.AddInt32("srcdev", row.sourceIdentity.device));
    CheckStoredField(entry.AddInt64("srcino", row.sourceIdentity.inode));
    CheckStoredField(entry.AddInt32("spdev", row.sourceParent.device));
    CheckStoredField(entry.AddInt64("spino", row.sourceParent.inode));
    CheckStoredField(entry.AddInt32("tpdev", row.targetParent.device));
    CheckStoredField(entry.AddInt64("tpino", row.targetParent.inode));
    CheckStoredField(entry.AddString("rootstamp", row.guard.rootStamp.c_str()));
    CheckStoredField(entry.AddString("digest", row.guard.contents.c_str()));
    CheckStoredField(data.AddMessage("row", &entry));
  }
  return data;
}
std::optional<Job> DecodeFileHistory(const BMessage &data) {
  const int64 boot = Boot();
  if (data.what != 'rfu1' || boot <= 0 || data.GetInt64("boot", 0) != boot)
    return {};
  const int32 actionCode = data.GetInt32("action", -1);
  Action action;
  if (actionCode == static_cast<int32>(Action::Rename))
    action = Action::Rename;
  else if (actionCode == static_cast<int32>(Action::Move))
    action = Action::Move;
  else
    return {};
  const auto count = StoredCount(data, "row");
  if (count < 1) return {};
  std::shared_ptr<PreviewPinBudget> budget;
  try {
    budget = std::make_shared<PreviewPinBudget>();
  } catch (const std::runtime_error &) {
    return {};
  }
  auto step = std::make_shared<LocalHistoryStep>();
  for (int32 i = 0; i < count; ++i) {
    const auto entry = StoredItem(data, "row", i);
    const std::string source = entry.GetString("source", "");
    const std::string target = entry.GetString("target", "");
    const std::string priorStamp = entry.GetString("stamp", "");
    const NodeIdentity srcId{entry.GetInt32("srcdev", -1), entry.GetInt64("srcino", -1)};
    const NodeIdentity srcParent{entry.GetInt32("spdev", -1), entry.GetInt64("spino", -1)};
    const NodeIdentity tgtParent{entry.GetInt32("tpdev", -1), entry.GetInt64("tpino", -1)};
    const std::string rootStamp = entry.GetString("rootstamp", "");
    const std::string digest = entry.GetString("digest", "");
    if (source.empty() || source.front() != '/' ||
        target.empty() || target.front() != '/' ||
        rootStamp.empty() ||
        srcId.device < 0 || srcId.inode < 0 ||
        srcParent.device < 0 || srcParent.inode < 0 ||
        tgtParent.device < 0 || tgtParent.inode < 0 ||
        !BootBfs(srcId.device) || !BootBfs(srcParent.device) || !BootBfs(tgtParent.device))
      return {};
    try {
      auto pins = std::make_shared<LocalHistoryPins>();
      pins->budget = budget;
      const auto fromPath = ParentLocation(source);
      pins->from = std::make_shared<PinnedDirectory>(
          fromPath, srcParent.device, srcParent.inode, true);
      const auto toPath = ParentLocation(target);
      if (toPath == fromPath)
        pins->to = pins->from;
      else
        pins->to = std::make_shared<PinnedDirectory>(
            toPath, tgtParent.device, tgtParent.inode, true);
      pins->file = std::make_shared<ArchiveJobChecks::FD>(
          openat(pins->from->Descriptor(), Leaf(source).c_str(),
                 O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC));
      if (pins->file->n < 0) return {};
      struct stat st{};
      if (fstat(pins->file->n, &st)) return {};
      if (!S_ISREG(st.st_mode) || st.st_nlink != 1) return {};
      if (int32_t(st.st_dev) != srcId.device || int64_t(st.st_ino) != srcId.inode) return {};
      if (BulkRenameInternal::Stamp(st) != rootStamp) return {};
      // Target must be vacant; a collision would prevent the undo.
      struct stat targetSt{};
      if (!fstatat(pins->to->Descriptor(), Leaf(target).c_str(), &targetSt,
                   AT_SYMLINK_NOFOLLOW))
        return {};
      if (errno != ENOENT) return {};
      step->rows.push_back({source, target, priorStamp, srcId, srcParent, tgtParent,
                            {digest, rootStamp}, std::move(pins)});
    } catch (const std::runtime_error &) {
      return {};
    }
  }
  Job job;
  job.action = action;
  job.localHistory = std::move(step);
  for (const auto &row : job.localHistory->rows)
    job.sources.push_back(row.source);
  return job;
}
BMessage Encode(const Job &job, int64 boot) {
  BMessage data('rbu1');
  CheckStoredField(data.AddInt64("boot", boot));
  CheckStoredField(data.AddString("folder", job.destinationFolder.c_str()));
  CheckStoredField(data.AddInt32("device", job.expectedDestination.device));
  CheckStoredField(data.AddInt64("parent", job.expectedDestination.inode));
  for (const auto &path : job.sources) {
    BMessage row;
    const auto &guard = job.bulkFingerprints.at(path);
    CheckStoredField(row.AddString("leaf", Leaf(path).c_str()));
    CheckStoredField(row.AddString("restore", job.bulkNames.at(path).c_str()));
    CheckStoredField(row.AddInt64("inode", job.expectedSources.at(path).inode));
    CheckStoredField(row.AddString("stamp", guard.rootStamp.c_str()));
    CheckStoredField(row.AddString("digest", guard.contents.c_str()));
    CheckStoredField(data.AddMessage("row", &row));
  }
  return data;
}
std::optional<Job> Decode(const BMessage &record) {
  const void *raw = nullptr;
  ssize_t size = 0;
  if (record.what != 'rbck' || record.FindData("inverse", B_RAW_TYPE, &raw, &size) != B_OK ||
      size <= 0 || size > 1024 * 1024 || Digest(raw, size) != record.GetString("check", ""))
    return {};
  const char *p = static_cast<const char *>(raw);
  const auto data = DecodeMessageStore(std::vector<char>(p, p + size));
  if (data.what == 'rfu1')
    return DecodeFileHistory(data);
  const int64 boot = Boot();
  Job job;
  job.action = Action::UndoBulkRename;
  job.destinationFolder = data.GetString("folder", "");
  job.expectedDestination = {data.GetInt32("device", -1), data.GetInt64("parent", -1)};
  const auto count = StoredCount(data, "row");
  if (data.what != 'rbu1' || boot <= 0 || data.GetInt64("boot", 0) != boot || count < 1 ||
      !BootBfs(job.expectedDestination.device) || job.expectedDestination.inode < 0 ||
      job.destinationFolder.empty() || job.destinationFolder.front() != '/')
    return {};
  std::set<std::string> targets;
  for (int32 i = 0; i < count; ++i) {
    const auto row = StoredItem(data, "row", i);
    const std::string leaf = row.GetString("leaf", ""), restore = row.GetString("restore", "");
    ValidateEntryLeaf(leaf);
    ValidateEntryLeaf(restore);
    const auto path = Join(job.destinationFolder, leaf);
    const auto node = row.GetInt64("inode", -1);
    BulkRenameGuard guard{row.GetString("digest", ""), row.GetString("stamp", "")};
    if (node < 0 || guard.contents.size() != 64 || guard.rootStamp.empty() ||
        !job.bulkNames.emplace(path, restore).second || !targets.insert(restore).second)
      return {};
    job.sources.push_back(path);
    job.expectedSources.emplace(path, NodeIdentity{job.expectedDestination.device, node});
    job.bulkFingerprints.emplace(path, std::move(guard));
  }
  return job;
}
}

RestartRename::~RestartRename() {
  if (lock >= 0) close(lock);
}
std::optional<Job> RestartRename::Take(const std::string &file) {
  if (lock >= 0) return {};
  lock = open((file + ".lock").c_str(), O_RDWR | O_CREAT | O_NONBLOCK | O_CLOEXEC | O_NOFOLLOW, 0600);
  struct stat st{};
  if (lock < 0) return {};
  if (fstat(lock, &st) || !Private(st) || flock(lock, LOCK_EX | LOCK_NB)) {
    close(lock);
    lock = -1;
    return {};
  }
  if (lstat(file.c_str(), &st)) {
    if (errno == ENOENT) path = file;
    return {};
  }
  if (!Private(st)) return {};
  // Atomically retire the disk authority before installing its inverse in RAM.
  // A crash or failed directory flush must never offer the same record twice.
  std::vector<char> bytes;
  try {
    bytes = ReadMessageStoreBytes(file, true);
  } catch (const std::runtime_error &) {} // Still retire an empty or unreadable record.
  SaveMessageStore(file, BMessage('used'), &st);
  path = file;
  return Decode(DecodeMessageStore(bytes));
}
void RestartRename::Save(const Job &job) {
  const int64 boot = Boot();
  if (path.empty() || boot <= 0) return;
  BMessage data;
  if (job.localHistory && !job.localHistory->rows.empty() &&
      (job.action == Action::Rename || job.action == Action::Move)) {
    for (const auto &row : job.localHistory->rows)
      if (!BootBfs(row.sourceIdentity.device)) return;
    data = EncodeFileHistory(job, boot);
  } else if (job.action == Action::UndoBulkRename &&
             BootBfs(job.expectedDestination.device) && !job.sources.empty()) {
    data = Encode(job, boot);
  } else {
    return;
  }
  const ssize_t size = data.FlattenedSize();
  if (size <= 0 || size > 1024 * 1024) return;
  std::vector<char> bytes(size);
  CheckStoredField(data.Flatten(bytes.data(), size));
  BMessage record('rbck');
  CheckStoredField(record.AddData("inverse", B_RAW_TYPE, bytes.data(), size));
  CheckStoredField(record.AddString("check", Digest(bytes.data(), size).c_str()));
  SaveMessageStore(path, record);
}
}
