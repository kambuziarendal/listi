// SPDX-License-Identifier: MIT
#pragma once
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>

namespace Listi {
// Oldest to newest, in bytes per second. Each job owns its own bounded series.
struct CopyRateHistory {
  static constexpr std::size_t Capacity = 24;
  std::array<double, Capacity> values{};
  std::size_t count = 0;

  void Append(double rate) {
    if (count == Capacity) {
      std::move(values.begin() + 1, values.end(), values.begin());
      --count;
    }
    values[count++] = rate;
  }
};

class CopyRateSampler {
public:
  explicit CopyRateSampler(int32_t destinationDevice) : destination(destinationDevice) {}

  // Use the worker's monotonic active-copy clock (excludes pauses/questions).
  // Reset the clock at each file: scanning, publication and time between files
  // are not data transfer. A nested destination mount is not this target.
  void BeginFile(int32_t device, int64_t activeMicros) {
    measuring = destination >= 0 && device == destination;
    previous = activeMicros;
  }

  void Written(uint64_t bytes, int64_t activeMicros) {
    if (!measuring || activeMicros < previous) return;
    pendingBytes += bytes;
    elapsed += activeMicros - previous;
    previous = activeMicros;
    if (elapsed >= 250000) Flush();
  }

  void Flush() {
    if (!elapsed) return;
    history.Append(pendingBytes * 1000000.0 / elapsed);
    pendingBytes = 0;
    elapsed = 0;
  }

  const CopyRateHistory &History() const { return history; }

private:
  int32_t destination;
  bool measuring = false;
  int64_t previous = 0, elapsed = 0;
  double pendingBytes = 0;
  CopyRateHistory history;
};
}
