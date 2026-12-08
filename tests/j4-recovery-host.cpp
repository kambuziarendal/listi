// SPDX-License-Identifier: MIT
// Linux fixture adapter. Exercises the production copy witness, recovery
// inventory, and atomic message storage, not the Haiku UI or BFS publisher.
#include "FileRevisionKey.h"
#include "DestinationResourceQueue.h"
#include "RecoveryInventory.h"
#include "StagingSpace.h"
#include <array>
#include <filesystem>
#include <fcntl.h>
#include <iostream>
#include <future>
#include <stdexcept>
#include <sys/file.h>
#include <unistd.h>

namespace {
using namespace Listi;
namespace fs = std::filesystem;

void Require(bool success, const char *message) {
  if (!success) throw std::runtime_error(message);
}

struct File {
  File(const std::string &path, int flags) : fd(open(path.c_str(), flags | O_NOFOLLOW, 0600)) {
    Require(fd >= 0, "Cannot open fixture object");
  }
  ~File() { close(fd); }
  File(const File &) = delete;
  const int fd;
  struct stat Stat() const {
    struct stat st{};
    Require(fstat(fd, &st) == 0, "Cannot identify fixture object");
    return st;
  }
};

void Unused(const std::string &destination) {
  struct stat st{};
  Require(lstat(destination.c_str(), &st) != 0 && errno == ENOENT, "Destination is occupied");
}

void Publish(RecoveryRecord &record, const File &part, const File &parent, const std::string &destination) {
  record.PrepareCopyPublication();
  const auto inode = "/proc/self/fd/" + std::to_string(part.fd);
  Require(linkat(AT_FDCWD, inode.c_str(), AT_FDCWD, destination.c_str(), AT_SYMLINK_FOLLOW) == 0,
          "Cannot publish over an existing fixture object");
  Require(unlink(record.Stage().c_str()) == 0 && fsync(parent.fd) == 0,
          "Cannot durably retire fixture part");
  record.Retire();
}

void Copy(const std::string &inventory, const std::string &source, const std::string &destination,
          int stopPercent) {
  Unused(destination);
  const auto folder = fs::path(destination).parent_path().string();
  File input(source, O_RDONLY), parent(folder, O_RDONLY | O_DIRECTORY);
  RecoveryRecord record("copy", folder, ".listi-copy-", source, destination, inventory);
  File part(record.Stage(), O_RDWR | O_CREAT | O_EXCL);
  Require(flock(part.fd, LOCK_EX | LOCK_NB) == 0, "Stage is busy");
  const auto stage = part.Stat(), original = input.Stat();
  record.Advance(RecoveryPhase::Writing, &stage);
  std::array<char, 65536> buffer{};
  off_t written = 0;
  while (written < original.st_size) {
    const auto count = read(input.fd, buffer.data(), buffer.size());
    Require(count > 0, "Fixture source ended early");
    Require(WriteStaging(part.fd, buffer.data(), count) == count, "Short fixture write");
    written += count;
    if (written == original.st_size / 4) {
      Require(fsync(parent.fd) == 0, "Cannot flush fixture parent");
      record.SaveCopyCheckpoint(CaptureCopyCheckpoint(input.fd, part.fd, FileRevisionKey(original)));
    }
    if (stopPercent && written * 100 >= original.st_size * stopPercent)
      _exit(75); // No normal teardown or publication.
  }
  Require(fsync(part.fd) == 0, "Cannot sync fixture");
  Publish(record, part, parent, destination);
}

void Resume(const PartialCopyReview &copy, const std::string &mode,
            const CopyCheckpointPoll &beforeFirstWrite = {}) {
  const auto folder = fs::path(copy.destination).parent_path().string();
  File input(copy.source, O_RDONLY), part(copy.stage, O_RDWR), parent(folder, O_RDONLY | O_DIRECTORY);
  Require(flock(part.fd, LOCK_EX | LOCK_NB) == 0, "Stage is busy");
  RecoveryRecord record(copy);
  record.ConfirmCopyCheckpoint(copy);
  if (mode == "occupied-late") {
    File occupied(copy.destination, O_WRONLY | O_CREAT | O_EXCL);
    const char bytes[] = "late occupant";
    Require(write(occupied.fd, bytes, sizeof(bytes) - 1) == sizeof(bytes) - 1,
            "Cannot create late occupied fixture");
  }
  Unused(copy.destination);
  const auto counts = ResumeCopyPart(input.fd, part.fd, copy.checkpoint, copy.stageRevision, {},
      [&](size_t) {
        if (mode == "cancel") throw std::runtime_error("Cancelled after first suffix block");
      }, beforeFirstWrite);
  Publish(record, part, parent, copy.destination);
  std::cout << "payload_bytes=" << counts.payloadBytes << " verification_bytes="
            << counts.verificationBytes << " fixture_publication_bytes=0\n";
}
void ResumeWithSpace(const PartialCopyReview &copy, const std::string &mode) {
  const auto source = copy.sourceIdentity.st_size;
  const auto part = copy.stageIdentity.st_size;
  Require(copy.space.stageGrowth == uint64_t(source - part) && copy.space.newTarget == uint64_t(source),
          "Recovery review did not estimate both allocations");
  constexpr uint64_t volumeBlocks = 16 * 1024 * 1024;
  const uint64_t growths = part == source ? 1 : 2;
  const uint64_t fit = uint64_t(source) + uint64_t(source - part) +
      growths * 256 * 1024 + volumeBlocks / 400;
  const StagingSpaceSample exact{volumeBlocks, fit, 1}, shortByOne{volumeBlocks, fit - 1, 1};
  Require(EstimatePartialResumeSpace(source, part, exact).state == BfsCopySpaceState::Enough,
          "Exact fit was refused");
  Require(EstimatePartialResumeSpace(source, part, shortByOne).state == BfsCopySpaceState::Insufficient,
          "One-byte shortage was admitted");
  const StagingSpaceSample separateFit{200, 132, 4096}, shortByBlock{200, 131, 4096};
  Require(EstimatePartialResumeSpace(4097, 4096, separateFit).state == BfsCopySpaceState::Enough &&
          EstimatePartialResumeSpace(4097, 4096, shortByBlock).state == BfsCopySpaceState::Insufficient,
          "Independent file allocations were not rounded separately");
  const auto large = std::numeric_limits<off_t>::max();
  Require(EstimatePartialResumeSpace(large, 1, {StagingSpaceSample{0,
              std::numeric_limits<uint64_t>::max(), 1}}).state == BfsCopySpaceState::Insufficient,
          "Required block counts wrapped");
  const auto hugeFree = EstimatePartialResumeSpace(large, 1,
      {StagingSpaceSample{0, std::numeric_limits<uint64_t>::max(), 4096}});
  Require(hugeFree.state == BfsCopySpaceState::Enough && !hugeFree.reportedFree,
          "Reported free bytes wrapped");

  std::atomic<uint64_t> reported{fit};
  const auto sample = [&]() -> std::optional<StagingSpaceSample> {
    if (mode == "unknown") return std::nullopt;
    return StagingSpaceSample{volumeBlocks, reported.load(), 1};
  };
  auto &scheduler = DestinationResourceQueue::Instance();
  const auto device = copy.parentIdentity.st_dev;
  const std::atomic<bool> open{false};
  DestinationResourceQueue::Lease existing;
  Require(scheduler.WaitForDestination(device, existing, open), "Cannot hold fixture volume");

  std::promise<void> checking;
  auto started = checking.get_future();
  auto worker = std::async(std::launch::async, [&] {
    DestinationResourceQueue::Lease lease;
    checking.set_value();
    Require(scheduler.WaitForDestination(device, lease, open), "Resume never acquired volume");
    RequirePartialResumeSpace(source, part, sample());
    Resume(copy, "confirm", [&] {
      if (mode == "verification-drop") reported.store(fit - 1);
      RequirePartialResumeSpace(source, part, sample());
    });
  });
  started.get();
  if (mode == "queue-drop") reported.store(fit - 1);
  Require(worker.wait_for(std::chrono::seconds(0)) == std::future_status::timeout,
          "Resume completed before the held volume was released");
  existing.Release();
  worker.get();
}

} // namespace

int main(int argc, char **argv) {
  try {
    Require(argc >= 3, "Expected command and inventory");
    const std::string command = argv[1], inventory = argv[2];
    if (command == "copy") {
      Require(argc == 6, "Expected source, destination, and stop percent");
      Copy(inventory, argv[3], argv[4], std::stoi(argv[5]));
      return 0;
    }
    std::optional<PartialCopyReview> copy;
    const auto mode = command == "journal" ? RecoveryReview::JournalOnly : RecoveryReview::CheckLocalPaths;
    const auto summary = ReviewRecovery(inventory, mode, nullptr, &copy);
    if (command == "journal" || command == "review") {
      std::cout << summary << '\n';
      if (copy) std::cout << "candidate=" << copy->destination << '\n';
    } else {
      Require((command == "resume" || command == "resume-space") && argc == 4,
              "Expected resume and mode");
      Require(copy.has_value(), "No eligible partial copy");
      if (command == "resume-space") ResumeWithSpace(*copy, argv[3]);
      else Resume(*copy, argv[3]);
    }
  } catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 1;
  }
}
