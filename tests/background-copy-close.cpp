// SPDX-License-Identifier: MIT
#include "BackgroundCopyClose.h"
#include "DestinationResourceQueue.h"
#include "LiveVolumeJobs.h"

#include <cassert>
#include <future>
#include <iostream>
#include <map>
#include <string>
#include <thread>

using namespace Listi;
using namespace std::chrono_literals;

namespace {
void ConfirmAndRestore() {
  BackgroundCopyClose owner;
  assert(!owner.Offer(CloseWork::Idle));
  assert(!owner.Offer(CloseWork::Other));
  unsigned shows = 0;
  const auto show = [&] {
    ++shows;
    return true;
  };
  const auto first = owner.Offer(CloseWork::LocalCopies);
  assert(owner.PromptPending() && !owner.Offer(CloseWork::LocalCopies));
  assert(!owner.Confirm(first, false, CloseWork::LocalCopies, false, show));
  const auto blocked = owner.Offer(CloseWork::LocalCopies);
  assert(!owner.Confirm(first, true, CloseWork::LocalCopies, false, show));
  assert(owner.MatchesPrompt(blocked));
  assert(!owner.Confirm(blocked, true, CloseWork::LocalCopies, true, show));
  const auto changed = owner.Offer(CloseWork::LocalCopies);
  assert(!owner.Confirm(changed, true, CloseWork::Other, false, show));
  assert(!owner.Backgrounded() && !shows);
  const auto missingPopup = owner.Offer(CloseWork::LocalCopies);
  assert(!owner.Confirm(missingPopup, true, CloseWork::LocalCopies, false, [] { return false; }));
  assert(!owner.Backgrounded());

  const auto finishing = owner.Offer(CloseWork::LocalCopies);
  assert(owner.Confirm(finishing, true, CloseWork::Idle, false, show));
  assert(owner.Backgrounded() && shows == 1);
  assert(owner.SeparateOperations(false, false)); // Force presentation for docked users.
  assert(!owner.SeparateOperations(true, true)); // Native app shutdown temporarily redocks.
  assert(owner.SeparateOperations(false, false)); // A refused quit must bring the popup back.
  owner.Restore();
  assert(!owner.Backgrounded() && !owner.SeparateOperations(false, false));
  assert(owner.SeparateOperations(true, false)); // Keep the existing detached preference.
}

void KeepQueueAndReceipt() {
  BackgroundCopyClose owner;
  auto &queue = DestinationResourceQueue::Instance();
  std::mutex windowLock;
  std::promise<void> conflict, answer, finished;
  auto decision = conflict.get_future();
  auto respond = answer.get_future();
  auto receiptReady = finished.get_future();
  std::map<int, std::string> receipts;
  std::vector<LiveVolumeJob> liveJobs{{1, "Copy: first", "/volume/first", LiveJobState::Decision},
      {2, "Copy: second", "/volume/second", LiveJobState::Queued}};

  std::thread worker([&] {
    for (const auto &job : liveJobs) {
      DestinationResourceQueue::Lease lease;
      std::unique_lock lock(windowLock);
      queue.WaitForDispatch(lock, lease, [&](const auto &claim) { return claim(23); });
      lock.unlock();
      if (job.operation == 1) {
        conflict.set_value();
        respond.get();
      }
      receipts.emplace(job.operation, job.destination);
    }
    finished.set_value();
  });

  assert(decision.wait_for(5s) == std::future_status::ready);
  const auto ticket = owner.Offer(CloseWork::LocalCopies);
  assert(owner.Confirm(ticket, true, CloseWork::LocalCopies, false, [] { return true; }));
  assert(owner.Backgrounded() && HasLiveVolumeJob(liveJobs, 1) && HasLiveVolumeJob(liveJobs, 2));
  answer.set_value(); // Answer in the same owner presentation.
  assert(receiptReady.wait_for(5s) == std::future_status::ready);
  worker.join();
  assert(owner.Backgrounded() && owner.SeparateOperations(false, false));
  assert(receipts.at(1) == "/volume/first" && receipts.at(2) == "/volume/second");
  owner.Restore(); // Popup close or Show browser; the owner and its receipts persist.
  assert(!owner.Backgrounded() && receipts.size() == 2);
}
} // namespace

int main() {
  ConfirmAndRestore();
  KeepQueueAndReceipt();
  std::cout << "PASS: guarded hide, stale prompt rejection, popup restore and retained queue receipts\n";
}
