// SPDX-License-Identifier: MIT
#include "DeferredReconnect.h"
#include "DestinationResourceQueue.h"
#include "OperationQueueOrder.h"

#include <cassert>
#include <deque>
#include <filesystem>
#include <fstream>
#include <future>
#include <iostream>
#include <thread>
#include <vector>

using namespace Listi;
using namespace std::chrono_literals;
namespace fs = std::filesystem;

namespace {
constexpr int32_t originalDevice = 17, returningDevice = 29, unrelatedDevice = 41;
struct Job {
  bool deferred = true;
  int32_t destinationResource = -1;
  DeferredReconnect reconnect;
};

template<class ReturningFolder>
auto Probe(const std::vector<int32_t> &mounts, ReturningFolder returningFolder) {
  size_t next = 0;
  return FindReconnectedDestination([&]() -> std::optional<int32_t> {
    if (next == mounts.size()) return std::nullopt;
    return mounts[next++];
  }, returningFolder, [] { return true; });
}

std::string Read(const fs::path &path) {
  std::ifstream input(path, std::ios::binary);
  assert(input);
  return {std::istreambuf_iterator<char>(input), {}};
}

void CheckWaiting(const fs::path &folder, const fs::path &source, const std::string &data,
                  const std::string &scenario) {
  auto &scheduler = DestinationResourceQueue::Instance();
  const auto destination = folder / scenario;
  std::optional<std::string> mountedFolder = folder.string();
  const auto identify = [&](int32_t device) -> std::optional<std::string> {
    return device == returningDevice ? mountedFolder : std::nullopt;
  };
  std::deque<Job> jobs(1);
  jobs.front().reconnect.destination = Probe({originalDevice, unrelatedDevice, returningDevice}, identify);
  assert(jobs.front().reconnect.Ready());
  assert(jobs.front().reconnect.destination->device == returningDevice);
  assert(jobs.front().destinationResource == -1); // Not an ordinary priority/close job.

  std::mutex ordinaryLock, reconnectLock;
  DestinationResourceQueue::Lease ordinary;
  {
    std::unique_lock lock(ordinaryLock);
    scheduler.WaitForDispatch(lock, ordinary, [&](const auto &claim) { return claim(returningDevice); });
  }
  std::promise<void> blocked;
  auto waiting = blocked.get_future();
  auto worker = std::async(std::launch::async, [&] {
    DestinationResourceQueue::Lease lease;
    std::unique_lock lock(reconnectLock);
    auto next = jobs.end();
    bool signalled = false;
    scheduler.WaitForDispatch(lock, lease, [&](const auto &claim) {
      if (jobs.empty()) return true;
      next = FindRunnableJob(jobs, claim);
      if (next != jobs.end()) return true;
      if (!signalled) {
        blocked.set_value();
        signalled = true;
      }
      return false;
    });
    if (jobs.empty()) return std::string("cancelled");
    const auto verified = *next->reconnect.destination;
    lock.unlock();
    try {
      RevalidateReconnectedDestination(verified.device, verified.folder, identify, [&] {
        assert(!fs::exists(destination) && Read(source) == data);
        if (scenario == "during-source-verification") mountedFolder.reset();
      });
      assert(fs::copy_file(source, destination));
      return std::string("copied");
    } catch (const std::runtime_error &error) {
      return std::string(error.what());
    }
  });
  assert(waiting.wait_for(5s) == std::future_status::ready);
  assert(!fs::exists(destination));
  {
    std::lock_guard lock(reconnectLock);
    if (scenario == "cancelled") jobs.clear();
    if (scenario == "disconnected") mountedFolder.reset();
    if (scenario == "swapped") mountedFolder = folder.string() + "-wrong-disk";
    ordinary.Release();
  }
  const auto outcome = worker.get();
  if (scenario == "success") {
    assert(outcome == "copied" && Read(destination) == data);
  } else {
    assert(!fs::exists(destination));
    if (scenario == "cancelled") assert(outcome == "cancelled");
    else assert(outcome == "Backup disk changed again before the deferred copy started.");
  }
  std::cout << scenario << ": " << outcome << '\n';
}
} // namespace

int main(int argc, char **argv) {
  assert(argc == 2);
  const fs::path folder = argv[1];
  const auto source = folder / "source";
  const std::string data("deferred\0copy", 13);
  std::ofstream(source, std::ios::binary).write(data.data(), data.size());

  std::deque<Job> waiting(1);
  const auto unrelated = [](int32_t) { return std::optional<std::string>{}; };
  waiting.front().reconnect.destination = Probe({originalDevice, unrelatedDevice}, unrelated);
  assert(!waiting.front().reconnect.Ready());
  const auto noClaim = [](int32_t) -> bool { assert(false && "Unexpected volume reservation"); return false; };
  assert(FindRunnableJob(waiting, noClaim) == waiting.end());
  const auto verifyOrFail = [&](auto folderLookup) {
    try {
      waiting.front().reconnect.destination = Probe({originalDevice, returningDevice, unrelatedDevice}, folderLookup);
      assert(false && "Expected only a terminal error");
    } catch (const std::runtime_error &error) {
      waiting.front().reconnect.error = error.what();
    }
    assert(waiting.front().reconnect.Ready() && !waiting.front().reconnect.destination);
    assert(FindRunnableJob(waiting, noClaim) == waiting.begin());
  };
  verifyOrFail([](int32_t device) -> std::optional<std::string> {
    if (device == returningDevice) throw std::runtime_error("Original backup folder was replaced.");
    return std::nullopt;
  });
  assert(waiting.front().reconnect.error == "Original backup folder was replaced.");
  verifyOrFail([&](int32_t device) -> std::optional<std::string> {
    if (device == originalDevice) return std::nullopt;
    return folder.string();
  });
  assert(waiting.front().reconnect.error == "More than one mounted volume matches this backup disk.");

  for (const std::string scenario : {"cancelled", "disconnected", "swapped", "during-source-verification", "success"})
    CheckWaiting(folder, source, data, scenario);
  assert(Read(source) == data);
  std::cout << "PASS: verified new device, non-reserving pending/errors, cancel, stale mount, and byte readback\n";
}
