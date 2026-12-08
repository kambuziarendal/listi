// SPDX-License-Identifier: MIT
#pragma once

#include <cstdint>
#include <cstddef>
#include <functional>
#include <string>
#include <sys/types.h>

namespace Listi {
// The caller owns the open regular-file descriptors and an exclusive lock on
// the private part. Neither function publishes a public name.
struct ResumeCounts {
  uint64_t payloadBytes = 0;       // Source bytes written to the part on resume.
  uint64_t verificationBytes = 0;  // Bytes read solely for comparison.
  std::string verifiedSha256;
};

// Captured after the ordinary copier has written a prefix. The journal owns
// the stage identity; the witness binds the full source and durable prefix.
struct CopyCheckpointWitness {
  std::string sourceRevision, prefixDigest, sourceDigest;
  off_t offset = 0;
};
using CopyCheckpointPoll = std::function<void()>;
CopyCheckpointWitness CaptureCopyCheckpoint(int source, int part,
    const std::string &sourceRevision, const CopyCheckpointPoll &poll = {});
ResumeCounts ResumeCopyPart(int source, int part, const CopyCheckpointWitness &,
    const std::string &reviewedPartRevision,
    const CopyCheckpointPoll &poll = {}, const std::function<void(size_t)> &progress = {},
    const CopyCheckpointPoll &beforeFirstWrite = {});

std::string WriteCopyCheckpoint(int source, int emptyPart, off_t offset);
ResumeCounts FinishCopyCheckpoint(int source, int part, const std::string &ticket);
}
