// SPDX-License-Identifier: MIT
#pragma once

#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

namespace Listi {
struct LiveJobKey {
  int64_t owner = 0, operation = 0;

  bool operator==(const LiveJobKey &other) const {
    return owner == other.owner && operation == other.operation;
  }
};

enum class LiveJobState { Queued, Running, Paused, Decision, Cancelling };

struct LiveVolumeJob {
  int64_t operation;
  std::string label, destination;
  LiveJobState state;

  bool operator==(const LiveVolumeJob &other) const {
    return operation == other.operation && label == other.label &&
        destination == other.destination && state == other.state;
  }
};

inline bool HasLiveVolumeJob(const std::vector<LiveVolumeJob> &jobs, int64_t operation) {
  return std::any_of(jobs.begin(), jobs.end(),
      [operation](const LiveVolumeJob &job) { return job.operation == operation; });
}

// Resolve by owner first; job numbers only have meaning within that owner.
template<class Owners>
auto FindLiveJobOwner(const Owners &owners, LiveJobKey key) {
  auto owner = owners.find(key.owner);
  return owner != owners.end() && HasLiveVolumeJob(owner->second.liveJobs, key.operation)
      ? owner : owners.end();
}
} // namespace Listi
