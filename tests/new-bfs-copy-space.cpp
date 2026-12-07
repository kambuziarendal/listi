// SPDX-License-Identifier: MIT
#include "BfsCopySpace.h"
#include "DestinationResourceQueue.h"

#include <cassert>
#include <filesystem>
#include <fstream>
#include <future>
#include <iostream>

using namespace Listi;
using namespace std::chrono_literals;
namespace fs = std::filesystem;

namespace {
std::string Read(const fs::path &path) {
  std::ifstream input(path, std::ios::binary);
  assert(input);
  return {std::istreambuf_iterator<char>(input), {}};
}

void RunCopyFixture(const fs::path &source, const fs::path &folder,
                    const std::optional<StagingSpaceSample> &sample) {
  // The native CopyEntry makes this decision before creating its journal
  // and stage. Model only the ensuing two-allocation publication here.
  RequireNewBfsCopySpace(fs::file_size(source), sample);
  const auto stage = folder / "stage", journal = folder / "journal", output = folder / "output";
  std::ofstream(journal) << "copy active";
  assert(fs::copy_file(source, stage));
  assert(fs::copy_file(stage, output));
  assert(fs::exists(stage) && Read(stage) == Read(output));
  fs::remove(stage);
  fs::remove(journal);
}
} // namespace

int main(int argc, char **argv) {
  assert(argc == 2);
  const fs::path target = argv[1], source = target / "source";
  const std::string payload("new BFS copy\0fixture", 20);
  std::ofstream(source, std::ios::binary).write(payload.data(), payload.size());
  const auto size = payload.size();
  assert(EstimateNewBfsCopySpace(kLargeBfsCopySize, {}).stageGrowth == uint64_t(kLargeBfsCopySize));

  constexpr uint64_t total = 16 * 1024 * 1024;
  const uint64_t exact = 2 * size + 2 * 256 * 1024 + total / 400;
  const auto preview = EstimateNewBfsCopySpace(size, StagingSpaceSample{total, exact, 1});
  assert(preview.state == BfsCopySpaceState::Enough && preview.stageGrowth == size &&
         preview.newTarget == size && preview.reportedFree == exact);
  assert(EstimateNewBfsCopySpace(size, StagingSpaceSample{total, exact - 1, 1}).state ==
         BfsCopySpaceState::Insufficient);
  const auto extreme = EstimateNewBfsCopySpace(std::numeric_limits<off_t>::max(),
      StagingSpaceSample{UINT64_MAX, UINT64_MAX, 4096});
  assert(extreme.state == BfsCopySpaceState::Enough && !extreme.reportedFree);

  for (const std::string mode : {"queued-shortage", "unknown", "retry-exact-fit"}) {
    auto &scheduler = DestinationResourceQueue::Instance();
    DestinationResourceQueue::Lease owner;
    constexpr int32_t device = 9;
    const std::atomic<bool> closed{false};
    assert(scheduler.WaitForDestination(device, owner, closed));
    std::atomic<uint64_t> available{exact};
    std::promise<void> started;
    auto attempts = started.get_future();
    auto worker = std::async(std::launch::async, [&] {
      DestinationResourceQueue::Lease lease;
      started.set_value();
      assert(scheduler.WaitForDestination(device, lease, closed));
      std::optional<StagingSpaceSample> sample;
      if (mode != "unknown") sample = StagingSpaceSample{total, available.load(), 1};
      try {
        RunCopyFixture(source, target, sample);
        return std::string("delivered");
      } catch (const std::runtime_error &error) {
        return std::string(error.what());
      }
    });
    attempts.wait();
    if (mode == "queued-shortage") available.store(exact - 1);
    assert(worker.wait_for(0s) == std::future_status::timeout);
    owner.Release();
    const auto result = worker.get();
    assert(!fs::exists(target / "stage") && !fs::exists(target / "journal"));
    if (mode == "retry-exact-fit") {
      assert(result == "delivered" && Read(target / "output") == payload && Read(source) == payload);
    } else {
      assert(!fs::exists(target / "output"));
      assert(result.find("No copy data was written") != std::string::npos);
      assert(result.find(mode == "unknown" ? "Cannot determine" : "Not enough") == 0);
    }
    std::cout << mode << ": " << result << '\n';
  }
}
