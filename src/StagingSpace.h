// SPDX-License-Identifier: MIT
#pragma once
#include <algorithm>
#include <cerrno>
#include <cstdint>
#include <limits>
#include <mutex>
#include <optional>
#include <sys/stat.h>
#include <unistd.h>
#ifdef __HAIKU__
#include <fs_info.h>
#else
#include <sys/statvfs.h>
#endif

namespace Listi {
// Sample the shared volume, not just the current file: nested stages and
// other jobs consume the same available blocks.
struct StagingSpaceSample {
  uint64_t totalBlocks, freeBlocks, blockSize;
};

inline std::optional<StagingSpaceSample> ReadStagingSpace(int fd) {
  StagingSpaceSample sample;
#ifdef __HAIKU__
  struct stat st;
  fs_info volume;
  if (fstat(fd, &st) || fs_stat_dev(st.st_dev, &volume))
    return std::nullopt;
  if (volume.total_blocks < 0 || volume.free_blocks < 0 || volume.block_size <= 0) {
    errno = EIO;
    return std::nullopt;
  }
  sample = {uint64_t(volume.total_blocks), uint64_t(volume.free_blocks), uint64_t(volume.block_size)};
#else
  struct statvfs volume;
  if (fstatvfs(fd, &volume))
    return std::nullopt;
  sample = {volume.f_blocks, volume.f_bavail, volume.f_frsize};
#endif
  if (!sample.blockSize || sample.freeBlocks > sample.totalBlocks) {
    errno = EIO;
    return std::nullopt;
  }
  return sample;
}

// Keep the existing reserve: relative to volume capacity (0.25%, capped at
// 16 MiB, at least one volume block).
inline uint64_t StagingReserveBlocks(const StagingSpaceSample &sample) {
  return std::max<uint64_t>(
      1, std::min<uint64_t>(sample.totalBlocks / 400, 16 * 1024 * 1024 / sample.blockSize));
}

inline uint64_t StagingBlocksForGrowth(uint64_t growth, uint64_t block, bool bfs) {
  auto needed = growth / block + (growth % block != 0);
  // BFS may preallocate beyond the byte count and allocate extent metadata.
  if (bfs && growth)
    needed += std::min<uint64_t>(std::numeric_limits<uint64_t>::max() - needed,
                                 std::max<uint64_t>(1, 256 * 1024 / block));
  return needed;
}

inline bool StagingSpaceAvailable(int fd, uint64_t growth) {
  const auto sample = ReadStagingSpace(fd);
  if (!sample) return false;
#ifdef __HAIKU__
  constexpr bool bfsAllowance = true;
#else
  constexpr bool bfsAllowance = false;
#endif
  const auto reserve = StagingReserveBlocks(*sample);
  if (sample->freeBlocks < reserve ||
      StagingBlocksForGrowth(growth, sample->blockSize, bfsAllowance) > sample->freeBlocks - reserve) {
    errno = ENOSPC;
    return false;
  }
  return true;
}

// Include writes already admitted by this process but not yet visible in the
// filesystem free-block counter. No lock is held across filesystem calls: an
// unplugged disk must not stall an unrelated volume.
class PendingStagingWrite {
public:
  PendingStagingWrite(dev_t volume, size_t bytes) : volume(volume), bytes(bytes) {
    std::lock_guard<std::mutex> lock(mutex);
    for (auto *item = head; item; item = item->next) {
      if (item->volume != volume) continue;
      Add(item->bytes);
#ifdef __HAIKU__
      Add(256 * 1024); // Additional concurrent BFS allocation allowance.
#endif
    }
    Add(bytes);
    next = head;
    head = this;
  }
  ~PendingStagingWrite() {
    std::lock_guard<std::mutex> lock(mutex);
    auto **link = &head;
    while (*link != this)
      link = &(*link)->next;
    *link = next;
  }
  PendingStagingWrite(const PendingStagingWrite &) = delete;
  uint64_t total = 0;
private:
  void Add(uint64_t value) {
    total += std::min(value, std::numeric_limits<uint64_t>::max() - total);
  }
  dev_t volume;
  uint64_t bytes;
  PendingStagingWrite *next;
  static inline std::mutex mutex;
  static inline PendingStagingWrite *head = nullptr;
};

inline ssize_t WriteStaging(int fd, const void *data, size_t size) {
  struct stat st;
  if (fstat(fd, &st))
    return -1;
  PendingStagingWrite pending(st.st_dev, size);
  if (!StagingSpaceAvailable(fd, pending.total))
    return -1;
  return write(fd, data, size);
}

inline bool StagingGrowthAvailable(int fd, uint64_t end) {
  struct stat st;
  return !fstat(fd, &st) && st.st_size >= 0 &&
         StagingSpaceAvailable(fd, end > uint64_t(st.st_size)
                                       ? end - uint64_t(st.st_size) : 0);
}
} // namespace Listi
