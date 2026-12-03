// SPDX-License-Identifier: MIT
#pragma once

#include "StagingSpace.h"
#include <stdexcept>
#include <string>

namespace Listi {
enum class PartialSpaceState { Enough, Insufficient, Unknown };

struct PartialResumeSpace {
  uint64_t suffix = 0, newTarget = 0;
  std::optional<uint64_t> reportedFree;
  PartialSpaceState state = PartialSpaceState::Unknown;

  std::string Requirement() const {
    return "The volume needs room for " + std::to_string(suffix) +
        " remaining bytes and " + std::to_string(newTarget) +
        " bytes for the new BFS file at the same time, plus filesystem space.";
  }
  std::string ReportedFree() const {
    if (reportedFree)
      return " The volume reports " + std::to_string(*reportedFree) + " bytes free.";
    return "";
  }
};

inline PartialResumeSpace EstimatePartialResumeSpace(
    off_t source, off_t part, const std::optional<StagingSpaceSample> &sample) {
  if (source <= 0 || part < 0 || part > source)
    throw std::runtime_error("Invalid partial copy sizes. Check local paths again.");
  PartialResumeSpace result;
  result.suffix = uint64_t(source - part);
  result.newTarget = uint64_t(source);
  if (!sample || !sample->blockSize) return result;

  const auto block = sample->blockSize;
  if (sample->freeBlocks <= std::numeric_limits<uint64_t>::max() / block)
    result.reportedFree = sample->freeBlocks * block;
  const auto reserve = StagingReserveBlocks(*sample);
  const auto suffixBlocks = StagingBlocksForGrowth(result.suffix, block, true);
  const auto targetBlocks = StagingBlocksForGrowth(result.newTarget, block, true);
  // Round each file separately. Subtraction avoids adding two near-limit
  // allocation counts; both files must fit without reclaiming the part.
  const bool fits = sample->freeBlocks >= reserve &&
      suffixBlocks <= sample->freeBlocks - reserve &&
      targetBlocks <= sample->freeBlocks - reserve - suffixBlocks;
  result.state = fits ? PartialSpaceState::Enough : PartialSpaceState::Insufficient;
  return result;
}

// Indicates refusal before touching the saved part or journal, not a write
// failure after resuming.
class PartialResumeSpaceError : public std::runtime_error {
  using std::runtime_error::runtime_error;
};

inline void RequirePartialResumeSpace(
    off_t source, off_t part, const std::optional<StagingSpaceSample> &sample) {
  const auto estimate = EstimatePartialResumeSpace(source, part, sample);
  if (estimate.state == PartialSpaceState::Enough) return;
  const std::string reason = estimate.state == PartialSpaceState::Unknown
      ? "Cannot determine available space to resume. "
      : "Not enough available space to resume. ";
  throw PartialResumeSpaceError(reason + estimate.Requirement() + estimate.ReportedFree() +
      " The saved part and recovery record are unchanged.");
}
} // namespace Listi
