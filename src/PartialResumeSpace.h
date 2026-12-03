// SPDX-License-Identifier: MIT
#pragma once

#include "BfsCopySpace.h"
#include <stdexcept>
#include <string>

namespace Listi {
inline BfsCopySpace EstimatePartialResumeSpace(
    off_t source, off_t part, const std::optional<StagingSpaceSample> &sample) {
  if (source <= 0 || part < 0 || part > source)
    throw std::runtime_error("Invalid partial copy sizes. Check local paths again.");
  return EstimateBfsCopySpace(uint64_t(source - part), uint64_t(source), sample);
}

// Indicates refusal before touching the saved part or journal, not a write
// failure after resuming.
class PartialResumeSpaceError : public std::runtime_error {
  using std::runtime_error::runtime_error;
};

inline void RequirePartialResumeSpace(
    off_t source, off_t part, const std::optional<StagingSpaceSample> &sample) {
  const auto estimate = EstimatePartialResumeSpace(source, part, sample);
  if (estimate.state == BfsCopySpaceState::Enough) return;
  const std::string reason = estimate.state == BfsCopySpaceState::Unknown
      ? "Cannot determine available space to resume. "
      : "Not enough available space to resume. ";
  throw PartialResumeSpaceError(reason + estimate.Requirement(" remaining bytes") + estimate.ReportedFree() +
      " The saved part and recovery record are unchanged.");
}
} // namespace Listi
