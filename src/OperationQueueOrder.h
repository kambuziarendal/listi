// SPDX-License-Identifier: MIT
#pragma once

#include <algorithm>
#include <cstdint>
#include <iterator>

namespace Listi {
enum class QueuePosition { Front, Back };
enum class QueueReorder { Moved, AlreadyThere, NotWaiting };

// Called with the owning queue locked. The active job is not in this range.
template<class Queue>
QueueReorder ReorderWaitingCopy(Queue &waiting, int64_t operation, QueuePosition position) {
  auto selected = std::find_if(waiting.begin(), waiting.end(), [operation](const auto &job) {
    return job.operation == operation;
  });
  if (selected == waiting.end() || selected->destinationResource < 0 || selected->deferred)
    return QueueReorder::NotWaiting;
  const auto after = std::next(selected);
  if (position == QueuePosition::Front) {
    if (selected == waiting.begin()) return QueueReorder::AlreadyThere;
    std::rotate(waiting.begin(), selected, after);
  } else {
    if (after == waiting.end()) return QueueReorder::AlreadyThere;
    std::rotate(selected, after, waiting.end());
  }
  return QueueReorder::Moved;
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
