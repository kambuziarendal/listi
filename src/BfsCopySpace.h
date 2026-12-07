// SPDX-License-Identifier: MIT
#pragma once

#include "StagingSpace.h"
#include <stdexcept>
#include <string>

namespace Listi {
inline constexpr off_t kLargeBfsCopySize = 8 * 1024 * 1024;

enum class BfsCopySpaceState { Enough, Insufficient, Unknown };

struct BfsCopySpace {
  uint64_t stageGrowth = 0, newTarget = 0;
  std::optional<uint64_t> reportedFree;
  BfsCopySpaceState state = BfsCopySpaceState::Unknown;

  // Only shown for a representable shortfall in the last capacity sample.
  std::optional<uint64_t> shortfallBytes;

  std::string ShortfallNotice() const {
    if (!shortfallBytes)
      return " Not enough space was available at the last check.";
    return " At the last check, available space was " + std::to_string(*shortfallBytes) +
        " bytes below the estimate including allocation allowances and reserve.";
  }

  std::string Requirement(const char *staging) const {
    return "The volume needs room for " + std::to_string(stageGrowth) +
        staging + " and " + std::to_string(newTarget) +
        " bytes for the new BFS file at the same time, plus filesystem space.";
  }
  std::string ReportedFree() const {
    if (reportedFree)
      return " The volume reports " + std::to_string(*reportedFree) + " bytes free.";
    return "";
  }
};

inline BfsCopySpace EstimateBfsCopySpace(
    uint64_t stageGrowth, uint64_t newTarget, const std::optional<StagingSpaceSample> &sample) {
  BfsCopySpace result;
  result.stageGrowth = stageGrowth;
  result.newTarget = newTarget;
  if (!sample || !sample->blockSize) return result;

  const auto block = sample->blockSize;
  if (sample->freeBlocks <= std::numeric_limits<uint64_t>::max() / block)
    result.reportedFree = sample->freeBlocks * block;
  const auto reserve = StagingReserveBlocks(*sample);
  const auto stageBlocks = StagingBlocksForGrowth(result.stageGrowth, block, true);
  const auto targetBlocks = StagingBlocksForGrowth(result.newTarget, block, true);
  // Round each file separately. Subtraction avoids adding two near-limit
  // allocation counts; both files must fit without reclaiming the part.
  const bool fits = sample->freeBlocks >= reserve &&
      stageBlocks <= sample->freeBlocks - reserve &&
      targetBlocks <= sample->freeBlocks - reserve - stageBlocks;
  result.state = fits ? BfsCopySpaceState::Enough : BfsCopySpaceState::Insufficient;
  if (!fits) {
    const auto max = std::numeric_limits<uint64_t>::max();
    if (stageBlocks <= max - reserve && targetBlocks <= max - reserve - stageBlocks) {
      const auto missing = reserve + stageBlocks + targetBlocks - sample->freeBlocks;
      if (missing <= max / block) result.shortfallBytes = missing * block;
    }
  }
  return result;
}

inline BfsCopySpace EstimateNewBfsCopySpace(off_t source,
    const std::optional<StagingSpaceSample> &sample) {
  if (source <= 0)
    throw std::runtime_error("Invalid source size. Select the file again.");
  return EstimateBfsCopySpace(uint64_t(source), uint64_t(source), sample);
}

inline void RequireNewBfsCopySpace(off_t source, const std::optional<StagingSpaceSample> &sample) {
  const auto estimate = EstimateNewBfsCopySpace(source, sample);
  if (estimate.state == BfsCopySpaceState::Enough) return;
  const std::string reason = estimate.state == BfsCopySpaceState::Unknown
      ? "Cannot determine available space before starting the copy. "
      : "Not enough available space to start the copy. ";
  throw std::runtime_error(reason + estimate.Requirement(" bytes for staging") +
      estimate.ReportedFree() + " No copy data was written.");
}
} // namespace Listi
