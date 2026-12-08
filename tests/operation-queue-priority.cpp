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
  assert(ReorderWaitingCopy(waiting, active, QueuePosition::Front) == QueueReorder::NotWaiting);
  assert(ReorderWaitingCopy(waiting, unrelated, QueuePosition::Front) == QueueReorder::NotWaiting);
  assert(ReorderWaitingCopy(waiting, reconnect, QueuePosition::Front) == QueueReorder::NotWaiting);
  assert(ReorderWaitingCopy(waiting, 0, QueuePosition::Front) == QueueReorder::NotWaiting);
  assert(Order(waiting) == original);
  assert(ReorderWaitingCopy(waiting, earlierCopy, QueuePosition::Back) == QueueReorder::Moved);
  assert((Order(waiting) == std::vector<int64_t>{independentCopy, retry, unrelated,
                                                reconnect, cancelled, earlierCopy}));
  assert(waiting.back().confirmation == "earlier witness");
  assert(ReorderWaitingCopy(waiting, earlierCopy, QueuePosition::Front) == QueueReorder::Moved);
  assert(Order(waiting) == original);
  assert(ReorderWaitingCopy(waiting, independentCopy, QueuePosition::Front) == QueueReorder::Moved);
  assert((Order(waiting) == std::vector<int64_t>{independentCopy, earlierCopy, retry,
                                                unrelated, reconnect, cancelled}));
  assert(ReorderWaitingCopy(waiting, earlierCopy, QueuePosition::Front) == QueueReorder::Moved);
  assert(Order(waiting) == original);
  assert(ReorderWaitingCopy(waiting, retry, QueuePosition::Front) == QueueReorder::Moved);
  assert((Order(waiting) == std::vector<int64_t>{retry, earlierCopy, independentCopy,
                                                unrelated, reconnect, cancelled}));
  assert(waiting.front().confirmation == "original retry witness");
  assert(ReorderWaitingCopy(waiting, retry, QueuePosition::Front) == QueueReorder::AlreadyThere);
  waiting.pop_back();
  assert(ReorderWaitingCopy(waiting, cancelled, QueuePosition::Front) == QueueReorder::NotWaiting);

  for (auto operation : {active, unrelated, reconnect, cancelled, int64_t{0}})
    assert(ReorderWaitingCopy(waiting, operation, QueuePosition::Back) == QueueReorder::NotWaiting);
  assert((Order(waiting) == std::vector<int64_t>{retry, earlierCopy, independentCopy,
                                                unrelated, reconnect}));
  assert(ReorderWaitingCopy(waiting, retry, QueuePosition::Back) == QueueReorder::Moved);
  assert((Order(waiting) == std::vector<int64_t>{earlierCopy, independentCopy,
                                                unrelated, reconnect, retry}));
  assert(waiting.back().confirmation == "original retry witness");
  assert(ReorderWaitingCopy(waiting, retry, QueuePosition::Back) == QueueReorder::AlreadyThere);
  std::deque<Job> single{waiting.front()};
  assert(ReorderWaitingCopy(single, earlierCopy, QueuePosition::Back) == QueueReorder::AlreadyThere);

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
    assert((Order(waiting) == std::vector<int64_t>{earlierCopy, reconnect, retry}));
    waiting[1].reconnect.error = "reconnect probe failed";
    // Make the reconnect failure and resource release visible together,
    // even if the waiting owner's condition variable wakes spuriously.
    otherOwner.Release();
  }
  owner.join();
  assert((dispatched == std::vector<int64_t>{active, independentCopy, unrelated,
                                            earlierCopy, reconnect, retry}));
  assert(waiting.empty() && ReorderWaitingCopy(waiting, retry, QueuePosition::Front) == QueueReorder::NotWaiting);
  std::cout << "PASS: stable front/back, stale targets refused, busy destination skipped, demoted retry runs after release. Dispatch:";
  for (auto operation : dispatched)
    std::cout << ' ' << operation;
  std::cout << '\n';
}
