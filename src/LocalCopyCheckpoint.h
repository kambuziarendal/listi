// SPDX-License-Identifier: MIT
#pragma once

#include <cstdint>
#include <string>
#include <sys/types.h>

namespace Listi {
// The caller owns the open regular-file descriptors and an exclusive lock on
// the private part. Neither function publishes a public name.
struct ResumeCounts {
  uint64_t payloadBytes = 0;       // Source bytes written to the part on resume.
  uint64_t verificationBytes = 0;  // Bytes read solely for comparison.
};

std::string WriteCopyCheckpoint(int source, int emptyPart, off_t offset);
ResumeCounts FinishCopyCheckpoint(int source, int part, const std::string &ticket);
}
