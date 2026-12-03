// SPDX-License-Identifier: MIT
#pragma once

#include <algorithm>
#include <cstdint>
#include <iterator>

namespace Listi {
enum class QueuePromotion { Moved, AlreadyFirst, NotWaiting };

// Called with the owning queue locked. The active job is not in this range.
template<class Queue>
QueuePromotion PromoteWaitingCopy(Queue &waiting, int64_t operation) {
  auto selected = std::find_if(waiting.begin(), waiting.end(), [operation](const auto &job) {
    return job.operation == operation;
  });
  if (selected == waiting.end() || selected->destinationResource < 0 || selected->deferred)
    return QueuePromotion::NotWaiting;
  if (selected == waiting.begin())
    return QueuePromotion::AlreadyFirst;
  std::rotate(waiting.begin(), selected, std::next(selected));
  return QueuePromotion::Moved;
}

// Priority selects order among runnable jobs, not a grant to use a busy
// destination. Reconnect failures are reported without a lease; a unique
// verified return uses that mount's device, never the original device.
template<class Queue, class Claim>
auto FindRunnableJob(Queue &waiting, const Claim &claim) {
  return std::find_if(waiting.begin(), waiting.end(), [&](const auto &job) {
    if (job.deferred) {
      if (!job.reconnect.error.empty()) return true;
      return job.reconnect.destination && claim(job.reconnect.destination->device);
    }
    return job.destinationResource < 0 || claim(job.destinationResource);
  });
}
} // namespace Listi
