// SPDX-License-Identifier: MIT
#pragma once

#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <set>
#include <utility>

namespace Listi {
// Only dispatch is shared. Job state, decisions and results stay in the
// owning window. A busy destination must not make its worker hold the lock
// while waiting, or block dispatch on another destination.
class DestinationResourceQueue {
public:
  class Lease {
  public:
    Lease() = default;
    Lease(const Lease &) = delete;
    Lease &operator=(const Lease &) = delete;
    ~Lease() { Release(); }

    void Release() {
      auto *queue = std::exchange(owner, nullptr);
      if (!queue) return;
      {
        std::lock_guard<std::mutex> lock(queue->mutex);
        queue->busy.erase(device);
      }
      queue->changed.notify_all();
    }

  private:
    friend class DestinationResourceQueue;
    DestinationResourceQueue *owner = nullptr;
    int32_t device = -1;
  };

  static DestinationResourceQueue &Instance() {
    static DestinationResourceQueue queue;
    return queue;
  }

  // The ready callback may claim one device and must return true if it does.
  // Queue decisions and reservation are therefore atomic with local cancel
  // and with dispatch from other windows.
  template<class Ready>
  void WaitForDispatch(std::unique_lock<std::mutex> &windowLock, Lease &lease, Ready ready) {
    for (;;) {
      std::unique_lock<std::mutex> lock(mutex);
      const auto claim = [&](int32_t device) {
        if (!busy.insert(device).second) return false;
        lease.owner = this;
        lease.device = device;
        return true;
      };
      if (ready(claim)) return;
      windowLock.unlock();
      changed.wait(lock);
      lock.unlock();
      windowLock.lock();
    }
  }

  // Called after changing local dispatch state (under its window lock).
  // Taking the dispatch lock makes notification race-free with wait setup.
  void WakeDispatch() {
    std::lock_guard<std::mutex> lock(mutex);
    changed.notify_all();
  }

private:
  std::mutex mutex;
  std::condition_variable changed;
  std::set<int32_t> busy;
};
} // namespace Listi
