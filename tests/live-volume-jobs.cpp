// SPDX-License-Identifier: MIT
#include "DestinationResourceQueue.h"
#include "LiveVolumeJobs.h"

#include <cassert>
#include <future>
#include <iostream>
#include <map>
#include <thread>

using namespace Listi;
using namespace std::chrono_literals;

struct Owner {
  std::vector<LiveVolumeJob> liveJobs;
};

int main() {
  auto &scheduler = DestinationResourceQueue::Instance();
  DestinationResourceQueue::Lease first;
  constexpr int32_t volume = 23;
  std::mutex firstWindow, secondWindow;
  {
    std::unique_lock lock(firstWindow);
    scheduler.WaitForDispatch(lock, first, [&](const auto &claim) { return claim(volume); });
  }
  const LiveJobKey firstKey{1, 1}, secondKey{2, 1};
  const LiveVolumeJob firstJob{1, "Copy: first", "/volume/first", LiveJobState::Running};
  const LiveVolumeJob queued{1, "Retry copy: second", "/volume/second", LiveJobState::Queued};
  auto running = queued;
  running.state = LiveJobState::Running;
  assert(!(queued == running));
  std::map<int64_t, Owner> owners{{firstKey.owner, {{firstJob}}}, {secondKey.owner, {{queued}}}};
  const auto firstOwner = FindLiveJobOwner(owners, firstKey);
  const auto secondOwner = FindLiveJobOwner(owners, secondKey);
  assert(firstOwner != owners.end() && firstOwner->second.liveJobs[0].destination == "/volume/first");
  assert(secondOwner != owners.end() && secondOwner->second.liveJobs[0].destination == "/volume/second");

  std::promise<void> blocked, active, finish;
  auto waited = blocked.get_future();
  auto activated = active.get_future();
  auto releaseSecond = finish.get_future();
  std::thread second([&] {
    DestinationResourceQueue::Lease lease;
    std::unique_lock lock(secondWindow);
    bool signalled = false;
    scheduler.WaitForDispatch(lock, lease, [&](const auto &claim) {
      if (claim(volume)) return true;
      if (!signalled) {
        blocked.set_value();
        signalled = true;
      }
      return false;
    });
    lock.unlock();
    active.set_value();
    releaseSecond.get();
  });
  assert(waited.wait_for(5s) == std::future_status::ready);
  assert(activated.wait_for(0s) == std::future_status::timeout);
  assert(secondOwner->second.liveJobs[0].state == LiveJobState::Queued);

  // A click sent from the last published snapshot must still pass the live
  // owner's recheck. The first job finished, but another owner has local ID 1.
  assert(FindLiveJobOwner(owners, firstKey) != owners.end());
  const std::vector<LiveVolumeJob> completed;
  assert(!HasLiveVolumeJob(completed, firstKey.operation));
  owners.at(firstKey.owner).liveJobs.clear();
  assert(FindLiveJobOwner(owners, firstKey) == owners.end());
  assert(FindLiveJobOwner(owners, secondKey) != owners.end());
  first.Release();
  assert(activated.wait_for(5s) == std::future_status::ready);
  owners.at(secondKey.owner).liveJobs = {running};
  const auto actual = FindLiveJobOwner(owners, secondKey);
  assert(actual != owners.end() && actual->second.liveJobs[0].state == LiveJobState::Running);

  finish.set_value();
  second.join();
  owners.erase(secondKey.owner);
  // A new window with its own ID 1 cannot inherit the earlier selection.
  owners.emplace(3, Owner{{queued}});
  assert(FindLiveJobOwner(owners, secondKey) == owners.end());
  assert(FindLiveJobOwner(owners, {3, 1}) != owners.end());
  std::cout << "PASS: two owners with job 1, genuine resource wait, same-key queued/running transition, stale finish and closed owner rejected\n";
}
