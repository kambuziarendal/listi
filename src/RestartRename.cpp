// SPDX-License-Identifier: MIT
#include "RestartRename.h"
#include "MessageStore.h"
#include "NamedEntry.h"
#include "Sha256.h"
#include "StoredFields.h"
#include <OS.h>
#include <fcntl.h>
#include <fs_info.h>
#include <sys/file.h>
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
  if (path.empty() || boot <= 0 || job.action != Action::UndoBulkRename ||
      !BootBfs(job.expectedDestination.device) || job.sources.empty())
    return;
  const auto data = Encode(job, boot);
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
