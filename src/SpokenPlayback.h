// SPDX-License-Identifier: MIT
#pragma once
#include "SpokenLibrary.h"
#include <atomic>
#include <memory>
#include <stdexcept>

namespace Listi {
class AudioOutputError : public std::runtime_error {
public:
  using std::runtime_error::runtime_error;
};
// One read-only local file at a time. No Tracker attributes or player-owned
// progress files: decoded frames and bookmark state are managed separately.
class SpokenPlayback {
public:
  SpokenPlayback(const SpokenPart& part, int64_t ms, int64_t fileEndMs, bool paused = false);
  ~SpokenPlayback();
  int64_t DurationMs() const;
  int64_t PositionMs() const;
  void Pause(bool paused);
  // The owner may be blocked in storage or Media Kit when the UI cancels.
  std::shared_ptr<std::atomic_bool> Cancellation() const;
  bool Preparing() const;
  bool Ended() const;
  bool Failed() const;
private:
  struct Stream;
  std::unique_ptr<Stream> stream;
};
}
