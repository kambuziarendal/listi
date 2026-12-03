// SPDX-License-Identifier: MIT
#include "LocalFileHistory.h"
#include "BulkRenameInternal.h"
#include "VirtualFile.h"
#include <algorithm>
#include <cstring>
#include <fcntl.h>
#include <fs_info.h>
#include <time.h>

namespace Listi {
// A verified new job may replace an older reservation, but never evict valid
// history just to attempt a rename. Limit the short-lived overlap across queues.
class TransientHistoryBudget {
public:
  TransientHistoryBudget() {
    if (inUse.test_and_set())
      throw std::runtime_error("Temporary history reservation in use.");
  }
  ~TransientHistoryBudget() { inUse.clear(); }
private:
  inline static std::atomic_flag inUse = ATOMIC_FLAG_INIT;
};
using BulkRenameInternal::Stamp;
namespace {
NodeIdentity Identity(const struct stat &s) {
  return {int32_t(s.st_dev), int64_t(s.st_ino)};
}
std::shared_ptr<PinnedDirectory> HoldParent(const std::string &path,
                                           const PinnedDirectory &parent) {
  struct stat st{};
  parent.Verify();
  if (fstat(parent.Descriptor(), &st))
    throw std::runtime_error("Cannot identify the file history directory.");
  return std::make_shared<PinnedDirectory>(path, st.st_dev, st.st_ino, true);
}
std::shared_ptr<ArchiveJobChecks::FD> HoldFile(const PinnedDirectory &directory,
                                              const std::string &leaf) {
  return std::make_shared<ArchiveJobChecks::FD>(openat(directory.Descriptor(), leaf.c_str(),
                                 O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC));
}
// BFS exposes (encoded_time & 0xfff0) << 14 nanoseconds. Until
// that time bucket has passed, another ordinary write can produce the same
// visible mtime/ctime, even on a pinned inode. Never admit future-dated or
// unsettled revisions; forward moves remain available without a receipt.
bool PastRevisionTick(const struct stat &st) {
  constexpr long quantum = 1L << 18;
  const auto &mtime = st.st_mtim;
  const auto &ctime = st.st_ctim;
  const auto &latest = mtime.tv_sec > ctime.tv_sec ||
      (mtime.tv_sec == ctime.tv_sec && mtime.tv_nsec > ctime.tv_nsec) ? mtime : ctime;
  // Bound requested sleep on this worker to 10 ms even if the clock stops.
  long remaining = 10000000;
  while (remaining > 0) {
    timespec now{};
    if (clock_gettime(CLOCK_REALTIME, &now) || now.tv_sec < latest.tv_sec)
      return false;
    if (now.tv_sec > latest.tv_sec && now.tv_sec - 1 > latest.tv_sec)
      return true;
    long elapsed = now.tv_nsec - latest.tv_nsec;
    if (now.tv_sec != latest.tv_sec)
      elapsed += 1000000000L;
    if (elapsed >= quantum)
      return true;
    if (elapsed < -quantum)
      return false;
    const timespec delay{0, std::min(remaining, std::max(quantum / 2, quantum - elapsed))};
    if (nanosleep(&delay, nullptr))
      return false;
    remaining -= delay.tv_nsec;
  }
  return false;
}
bool VerifyFile(const LocalHistoryPins &pins, const std::string &leaf, struct stat &st) {
  struct stat named{};
  pins.from->Verify();
  pins.to->Verify();
  // Ordinary receipts are BFS-only: lookup is case-sensitive. A matching
  // fstatat on the pinned parent is exact without scanning every sibling.
  return pins.file->n >= 0 && !fstat(pins.file->n, &st) && S_ISREG(st.st_mode) &&
      st.st_nlink == 1 && !fstatat(pins.from->Descriptor(), leaf.c_str(), &named,
                                    AT_SYMLINK_NOFOLLOW) && Stamp(named) == Stamp(st);
}
}

std::optional<LocalHistoryRow> BeginFileHistory(const std::string &source,
    const std::string &target, const struct stat &original, const PinnedDirectory &from,
    const PinnedDirectory &to, bool mayReclaim) {
  // Holding an external volume open would obstruct ordinary eject. No
  // speculative probes of other mounts or pins for folders/symlinks.
  fs_info volume{};
  if (!S_ISREG(original.st_mode) || original.st_nlink != 1 ||
      original.st_dev != dev_for_path("/boot") || fs_stat_dev(original.st_dev, &volume) ||
      strcmp(volume.fsh_name, "bfs") ||
      (volume.flags & (B_FS_IS_REMOVABLE | B_FS_IS_SHARED | B_FS_IS_READONLY)))
    return {};
  try {
    auto pins = std::make_shared<LocalHistoryPins>();
    try {
      pins->budget = std::make_shared<PreviewPinBudget>();
    } catch (const std::runtime_error &) {
      if (!mayReclaim)
        return {};
      pins->transient = std::make_shared<TransientHistoryBudget>();
    }
    pins->to = HoldParent(ParentLocation(source), from);
    pins->from = ParentLocation(source) == ParentLocation(target)
        ? pins->to : HoldParent(ParentLocation(target), to);
    pins->file = HoldFile(*pins->to, Leaf(source));
    struct stat opened{}, fromDir{}, toDir{};
    if (pins->file->n < 0 || fstat(pins->file->n, &opened) || Stamp(opened) != Stamp(original) ||
        fstat(pins->to->Descriptor(), &fromDir) || fstat(pins->from->Descriptor(), &toDir) ||
        fromDir.st_dev != original.st_dev || toDir.st_dev != original.st_dev)
      return {};
    // Start from a settled revision: an edit during the native rename must
    // not hide behind the allowed ctime change from moving the entry.
    if (!PastRevisionTick(opened) || fstat(pins->file->n, &opened) ||
        Stamp(opened) != Stamp(original))
      return {};
    return LocalHistoryRow{target, source, Stamp(original), Identity(original), Identity(toDir),
                           Identity(fromDir), {}, std::move(pins)};
  } catch (const std::runtime_error &) {
    return {}; // Ineligible or out of identity reservations. Forward work is unchanged.
  }
}

void FinishFileHistory(std::optional<LocalHistoryRow> &row, const struct stat &original,
                       Result &result, const Hooks &hooks) {
  if (!row)
    return;
  try {
    struct stat observed{}, previous{}, settled{};
    if (fstat(row->pins->file->n, &settled) || !PastRevisionTick(settled) ||
        !VerifyFile(*row->pins, Leaf(row->source), observed) ||
        !fstatat(row->pins->to->Descriptor(), Leaf(row->target).c_str(), &previous,
                 AT_SYMLINK_NOFOLLOW) || errno != ENOENT)
      return;
    // The native rename can update ctime, but no other source revision field.
    auto expected = original;
    expected.st_ctim = observed.st_ctim;
    if (Stamp(observed) != Stamp(settled) || Stamp(observed) != Stamp(expected))
      return;
    row->guard.rootStamp = Stamp(observed);
    if (row->pins->transient) {
      row->pins->budget = hooks.reclaimFileHistoryBudget();
      if (!row->pins->budget) {
        row.reset(); // Close the temporary handles before releasing their reservation.
        return;
      }
      row->pins->transient.reset();
    }
    if (!result.localHistoryUndo)
      result.localHistoryUndo = std::make_shared<LocalHistoryStep>();
    result.localHistoryUndo->rows.push_back(std::move(*row));
  } catch (const std::runtime_error &) {
    // The completed operation remains successful. Do not record a stale inverse.
  }
}

bool RebindLocalHistorySource(LocalHistoryRow &row, const BulkRenameGuard &successor) {
  if (!row.pins || (!row.guard.contents.empty() && row.guard.contents != successor.contents))
    return false;
  try {
    auto pins = std::make_shared<LocalHistoryPins>(*row.pins);
    pins->file = HoldFile(*pins->from, Leaf(row.source));
    struct stat current{};
    if (!VerifyFile(*pins, Leaf(row.source), current) || Stamp(current) != successor.rootStamp)
      return false;
    row.pins = std::move(pins);
    row.sourceIdentity = Identity(current);
    row.guard = successor;
    return true;
  } catch (const std::runtime_error &) {
    return false;
  }
}

std::shared_ptr<PreviewPinBudget> TakeFileHistoryBudget(const LocalHistoryStep &old) {
  // Queue must own the step exclusively and retire the complete job if this
  // succeeds. A budget still used by another file/step cannot be transferred.
  for (const auto &row : old.rows)
    if (row.pins && row.pins.unique() && row.pins->budget && row.pins->budget.unique())
      return std::move(row.pins->budget);
  return {};
}
}
