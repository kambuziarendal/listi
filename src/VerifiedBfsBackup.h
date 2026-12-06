// SPDX-License-Identifier: MIT
#pragma once
#include "ArchiveJobChecks.h"
#include "BulkRenameInternal.h"
#include "HeldEntry.h"

namespace Listi {
// Shared with bulk rename, including typed attributes, birth time and independent readback.
struct stat CloneVerifiedBfsFile(int input, const struct stat &selected, int output,
                                 const Hooks &hooks);

struct VerifiedBfsBackup {
  std::string path, revision;
  void Verify() const {
    struct stat named;
    ArchiveJobChecks::Require(!lstat(path.c_str(), &named) &&
        BulkRenameInternal::Stamp(named) == revision,
        "The saved revision changed or moved. Inspect " + path + ".");
  }
};

// Keep an independent snapshot as well as the captured inode. An outside process
// may still hold a writable descriptor for the original after its name moves.
inline VerifiedBfsBackup SaveBfsRevision(int parent, const std::string &leaf,
                                         const struct stat &selected, const HeldEntry &holder,
                                         const Hooks &hooks) {
  using ArchiveJobChecks::FD;
  using ArchiveJobChecks::Require;
  using BulkRenameInternal::Stamp;
  FD input(openat(parent, leaf.c_str(), O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC));
  struct stat current;
  Require(input.n >= 0 && !fstat(input.n, &current) && Stamp(current) == Stamp(selected),
          "Destination changed before backup.");
  const std::string saved = leaf == "Saved" ? "Saved revision" : "Saved";
  const auto folder = holder.DirectoryPath() + "/" + saved;
  const auto dir = holder.DirectoryDescriptor();
  Require(!mkdirat(dir, saved.c_str(), 0700), "Cannot create the snapshot directory: " + folder);
  Require(!fstatat(dir, saved.c_str(), &current, AT_SYMLINK_NOFOLLOW),
          "Cannot inspect the snapshot directory: " + folder);
  PinnedDirectory pinned(folder, current.st_dev, current.st_ino);
  const auto path = folder + "/" + leaf;
  FD output(openat(pinned.Descriptor(), leaf.c_str(),
                   O_RDWR | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600));
  Require(output.n >= 0, "Cannot create snapshot " + path + ": " + strerror(errno));
  const auto completed = CloneVerifiedBfsFile(input.n, selected, output.n, hooks);
  const int closing = output.n;
  output.n = -1;
  Require(!close(closing), "Cannot confirm snapshot close: " + path);
  pinned.Flush();
  holder.Flush({});
  Require(!fstat(input.n, &current) && Stamp(current) == Stamp(selected) &&
              !fstatat(parent, leaf.c_str(), &current, AT_SYMLINK_NOFOLLOW) &&
              Stamp(current) == Stamp(selected),
          "Destination changed while taking the backup. It was not replaced.");
  VerifiedBfsBackup backup{path, Stamp(completed)};
  backup.Verify();
  return backup;
}
} // namespace Listi
