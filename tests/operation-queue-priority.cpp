// SPDX-License-Identifier: MIT
#include "DestinationResourceQueue.h"
#include "DeferredReconnect.h"
#include "OperationQueueOrder.h"

#include <cassert>
#include <deque>
#include <future>
#include <iostream>
#include <thread>
#include <vector>

using namespace Listi;
using namespace std::chrono_literals;

namespace {
struct Job {
  int64_t operation;
  int32_t destinationResource;
  bool deferred = false;
  DeferredReconnect reconnect;
  std::string confirmation;
};

std::vector<int64_t> Order(const std::deque<Job> &waiting) {
  std::vector<int64_t> result;
  for (const auto &job : waiting)
    result.push_back(job.operation);
  return result;
}
} // namespace

int main() {
  constexpr int32_t shared = 5, independent = 9;
  constexpr int64_t active = 1, earlierCopy = 2, independentCopy = 3, retry = 4,
                    unrelated = 5, reconnect = 6, cancelled = 7;
  std::deque<Job> waiting{{earlierCopy, shared, false, {}, "earlier witness"},
                          {independentCopy, independent, false, {}, "independent witness"},
                          {retry, shared, false, {}, "original retry witness"},
                          {unrelated, -1, false, {}, "non-copy"},
                          {reconnect, shared, true, {}, "reconnect witness"},
                          {cancelled, independent, false, {}, "cancelled witness"}};
  const auto original = Order(waiting);
  assert(PromoteWaitingCopy(waiting, active) == QueuePromotion::NotWaiting);
  assert(PromoteWaitingCopy(waiting, unrelated) == QueuePromotion::NotWaiting);
  assert(PromoteWaitingCopy(waiting, reconnect) == QueuePromotion::NotWaiting);
  assert(PromoteWaitingCopy(waiting, 0) == QueuePromotion::NotWaiting);
  assert(Order(waiting) == original);
  assert(PromoteWaitingCopy(waiting, independentCopy) == QueuePromotion::Moved);
  assert((Order(waiting) == std::vector<int64_t>{independentCopy, earlierCopy, retry,
                                                unrelated, reconnect, cancelled}));
  assert(PromoteWaitingCopy(waiting, earlierCopy) == QueuePromotion::Moved);
  assert(Order(waiting) == original);
  assert(PromoteWaitingCopy(waiting, retry) == QueuePromotion::Moved);
  assert((Order(waiting) == std::vector<int64_t>{retry, earlierCopy, independentCopy,
                                                unrelated, reconnect, cancelled}));
  assert(waiting.front().confirmation == "original retry witness");
  assert(PromoteWaitingCopy(waiting, retry) == QueuePromotion::AlreadyFirst);
  waiting.pop_back();
  assert(PromoteWaitingCopy(waiting, cancelled) == QueuePromotion::NotWaiting);

  auto &scheduler = DestinationResourceQueue::Instance();
  std::mutex otherWindow, ownerWindow;
  DestinationResourceQueue::Lease otherOwner;
  {
    std::unique_lock lock(otherWindow);
    scheduler.WaitForDispatch(lock, otherOwner, [&](const auto &claim) { return claim(shared); });
  }

  std::promise<void> blocked;
  auto actuallyBlocked = blocked.get_future();
  std::vector<int64_t> dispatched{active};
  std::thread owner([&] {
    bool signalled = false;
    while (!waiting.empty()) {
      DestinationResourceQueue::Lease lease;
      std::unique_lock lock(ownerWindow);
      auto next = waiting.end();
      scheduler.WaitForDispatch(lock, lease, [&](const auto &claim) {
        next = FindRunnableJob(waiting, claim);
        if (next != waiting.end()) return true;
        if (!signalled) {
          blocked.set_value();
          signalled = true;
        }
        return false;
      });
      dispatched.push_back(next->operation);
      if (next->operation == retry)
        assert(next->confirmation == "original retry witness");
      waiting.erase(next);
    }
  });
  assert(actuallyBlocked.wait_for(5s) == std::future_status::ready);
  {
    std::lock_guard lock(ownerWindow);
    assert((dispatched == std::vector<int64_t>{active, independentCopy, unrelated}));
    assert((Order(waiting) == std::vector<int64_t>{retry, earlierCopy, reconnect}));
    waiting.back().reconnect.error = "reconnect probe failed";
    // Make the reconnect failure and resource release visible together,
    // even if the waiting owner's condition variable wakes spuriously.
    otherOwner.Release();
  }
  owner.join();
  assert((dispatched == std::vector<int64_t>{active, independentCopy, unrelated,
                                            retry, earlierCopy, reconnect}));
  assert(waiting.empty() && PromoteWaitingCopy(waiting, retry) == QueuePromotion::NotWaiting);
  std::cout << "PASS: stable priority, stale targets refused, busy destination skipped, retry wins after release\n";
}
