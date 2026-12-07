// SPDX-License-Identifier: MIT
#include "DestinationResourceQueue.h"

#include <cassert>
#include <filesystem>
#include <fstream>
#include <future>
#include <iostream>
#include <iterator>
#include <optional>
#include <sys/stat.h>
#include <thread>

namespace {
using Resources = Listi::DestinationResourceQueue;
namespace fs = std::filesystem;
using namespace std::chrono_literals;

int32_t Device(const fs::path &path) {
  struct stat st {};
  assert(stat(path.c_str(), &st) == 0);
  return st.st_dev;
}

void Await(std::future<void> &event) {
  assert(event.wait_for(5s) == std::future_status::ready);
  event.get();
}

void Copy(const fs::path &source, const fs::path &destination) {
  assert(fs::copy_file(source, destination));
}

std::string Read(const fs::path &path) {
  std::ifstream file(path, std::ios::binary);
  assert(file);
  return {std::istreambuf_iterator<char>(file), {}};
}
} // namespace

int main(int argc, char **argv) {
  assert(argc == 3);
  const fs::path first = argv[1], independent = argv[2];
  const auto sharedDevice = Device(first);
  const auto otherDevice = Device(independent);
  assert(sharedDevice != otherDevice);
  const auto source = first / "payload";
  const std::string contents("local copy\0payload\n", 19);
  std::ofstream(source, std::ios::binary).write(contents.data(), contents.size());
  fs::create_directory(first / "other-folder");
  assert(Device(first / "other-folder") == sharedDevice);

  auto &scheduler = Resources::Instance();
  std::mutex ownerMutex, survivorMutex, closingMutex, independentMutex;
  Resources::Lease owner;
  {
    std::unique_lock<std::mutex> lock(ownerMutex);
    scheduler.WaitForDispatch(lock, owner, [&](const auto &claim) { return claim(sharedDevice); });
  }

  std::promise<void> attempted, closedAttempted, closed, otherDone, delivered;
  auto attemptedEvent = attempted.get_future();
  auto closeAttemptedEvent = closedAttempted.get_future();
  auto closedEvent = closed.get_future();
  auto otherEvent = otherDone.get_future();
  auto deliveryEvent = delivered.get_future();
  bool stopping = false;
  const auto cancelled = first / "cancelled";
  const auto target = first / "other-folder" / "survivor";
  std::optional<fs::path> pending = cancelled;
  std::thread survivor([&] {
    Resources::Lease lease;
    std::unique_lock<std::mutex> lock(survivorMutex);
    bool signaled = false;
    scheduler.WaitForDispatch(lock, lease, [&](const auto &claim) {
      if (pending && claim(sharedDevice)) return true;
      if (!signaled) {
        attempted.set_value();
        signaled = true;
      }
      return false;
    });
    const auto selected = *pending;
    lock.unlock();
    Copy(source, selected);
    lease.Release();
    delivered.set_value();
  });
  Await(attemptedEvent);
  assert(!fs::exists(cancelled));
  {
    std::lock_guard<std::mutex> lock(survivorMutex);
    // Same-device job remains queued; cancel it and submit a different job
    // to another folder on that device before the device is released.
    pending.reset();
  }
  {
    std::lock_guard<std::mutex> lock(survivorMutex);
    pending = target;
    scheduler.WakeDispatch();
  }

  std::thread closing([&] {
    Resources::Lease lease;
    std::unique_lock<std::mutex> lock(closingMutex);
    bool signaled = false;
    scheduler.WaitForDispatch(lock, lease, [&](const auto &claim) {
      if (stopping) return true;
      if (claim(sharedDevice)) return true;
      if (!signaled) {
        closedAttempted.set_value();
        signaled = true;
      }
      return false;
    });
    assert(stopping);
    closed.set_value();
  });

  Await(closeAttemptedEvent);

  std::thread otherWindow([&] {
    Resources::Lease lease;
    std::unique_lock<std::mutex> lock(independentMutex);
    scheduler.WaitForDispatch(lock, lease, [&](const auto &claim) { return claim(otherDevice); });
    lock.unlock();
    Copy(source, independent / "delivered");
    otherDone.set_value();
  });
  Await(otherEvent);
  otherWindow.join();
  assert(Read(independent / "delivered") == contents);
  assert(deliveryEvent.wait_for(0s) == std::future_status::timeout);
  assert(!fs::exists(target));

  {
    std::lock_guard<std::mutex> lock(closingMutex);
    stopping = true;
    scheduler.WakeDispatch();
  }
  Await(closedEvent);
  closing.join();

  // Completing I/O releases before owner reporting, waking the same-device
  // waiter with no UI, timer or subsequent enqueue involved.
  Copy(source, first / "owner");
  owner.Release();
  Await(deliveryEvent);
  survivor.join();
  assert(Read(first / "owner") == contents);
  assert(Read(target) == contents);
  assert(!fs::exists(cancelled));
  std::cout << "PASS: same-device wait, queued cancel, window stop, independent device, release and payload readback\n";
}
