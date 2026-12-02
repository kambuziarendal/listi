// SPDX-License-Identifier: MIT
#include "CopyTiming.h"
#include "ApplicationServices.h"
#include "MessageStore.h"
#include <OS.h>
#include <algorithm>
#include <cmath>
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#include <mutex>
#include <vector>

namespace Listi {
namespace {
constexpr size_t kMaxMounts = 32;
struct Sample {
  int32_t device;
  int64_t bytes, usecs;
  bool Useful() const { return device >= 0 && bytes >= 65536 && usecs >= 1000; }
};
std::mutex cacheLock, storeLock;
std::vector<Sample> recent;

int64 BootTime() {
  system_info info{};
  return get_system_info(&info) == B_OK ? info.boot_time : 0;
}
std::vector<Sample> Read(const std::string &path, int64 boot) {
  auto saved = LoadMessageStore(path, true);
  std::vector<Sample> result;
  // VFS assigns increasing IDs within a boot, including on every remount.
  // A previous boot can assign these same numbers to entirely different disks.
  if (boot <= 0 || saved.what != 'ctim' || saved.GetInt64("boot", 0) != boot)
    return result;
  for (int32 i = 0; i < int32(kMaxMounts); ++i) {
    BMessage row;
    if (saved.FindMessage("sample", i, &row) != B_OK) break;
    Sample s{row.GetInt32("device", -1), row.GetInt64("bytes", 0), row.GetInt64("usecs", 0)};
    if (s.Useful()) result.push_back(s);
  }
  return result;
}
void Add(std::vector<Sample> &samples, Sample sample) {
  samples.erase(std::remove_if(samples.begin(), samples.end(),
      [&](const Sample &s) { return s.device == sample.device; }), samples.end());
  if (samples.size() >= kMaxMounts) samples.erase(samples.begin());
  samples.push_back(sample);
}
}
void LoadCopyTimings() {
  static std::once_flag loaded;
  std::call_once(loaded, [] {
    try {
      std::lock_guard<std::mutex> writer(storeLock);
      auto saved = Read(SettingsPath("Listi_copy_timings").String(), BootTime());
      std::lock_guard<std::mutex> lock(cacheLock);
      recent = std::move(saved);
    } catch (const std::exception &) {} // No usable history; Copy remains available.
  });
}

void RememberCopyTiming(int32_t device, int64_t bytes, int64_t usecs) {
  Sample sample{device, bytes, usecs};
  if (!sample.Useful()) return;
  try {
    std::lock_guard<std::mutex> writer(storeLock);
    {
      std::lock_guard<std::mutex> lock(cacheLock);
      Add(recent, sample);
    }
    const int64 boot = BootTime();
    if (boot <= 0) return;
    // The settings file is atomically replaced. Lock a separate stable inode
    // before the read/modify/write so another Listi team cannot lose a sample.
    const std::string path = SettingsPath("Listi_copy_timings").String();
    struct LockFile {
      int fd;
      ~LockFile() { if (fd >= 0) close(fd); }
    } file{open((path + ".lock").c_str(), O_RDWR | O_CREAT | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK, 0600)};
    struct stat st;
    if (file.fd < 0 || fstat(file.fd, &st) || !S_ISREG(st.st_mode) || flock(file.fd, LOCK_EX | LOCK_NB)) return;
    auto saved = Read(path, boot);
    Add(saved, sample);
    BMessage message('ctim');
    if (message.AddInt64("boot", boot) != B_OK) return;
    for (const auto &s : saved) {
      BMessage row;
      if (row.AddInt32("device", s.device) != B_OK || row.AddInt64("bytes", s.bytes) != B_OK ||
          row.AddInt64("usecs", s.usecs) != B_OK || message.AddMessage("sample", &row) != B_OK)
        return;
    }
    SaveMessageStore(path, message);
  } catch (const std::exception &) {} // Saving a hint cannot change a completed copy.
}

std::string RoughCopyTime(int32_t device, std::optional<uint64_t> selectedBytes) {
  const std::string prefix = "Rough copy time: ";
  if (!selectedBytes) return prefix + "size unknown";
  if (device < 0) return prefix + "volume unknown";
  std::lock_guard<std::mutex> lock(cacheLock);
  const auto found = std::find_if(recent.begin(), recent.end(),
      [&](const Sample &s) { return s.device == device; });
  if (found == recent.end()) return prefix + "no history for this volume";
  const double seconds = double(*selectedBytes) / double(found->bytes) * double(found->usecs) / 1e6;
  if (seconds < 1) return prefix + "under 1 s";
  if (seconds < 60) return prefix + std::to_string(std::lround(seconds)) + " s";
  if (seconds < 3600) return prefix + std::to_string(std::lround(seconds / 60)) + " min";
  if (seconds < 86400) return prefix + std::to_string(std::lround(seconds / 3600)) + " h";
  if (seconds < 86400 * 365) return prefix + std::to_string(std::lround(seconds / 86400)) + " days";
  return prefix + "over a year";
}
}
