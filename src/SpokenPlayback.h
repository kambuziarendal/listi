// SPDX-License-Identifier: MIT
#pragma once
#include "SpokenLibrary.h"
#include <memory>

namespace Listi {
// One read-only local file at a time. No Tracker attributes or player-owned
// progress files: decoded frames and bookmark state are managed separately.
class SpokenPlayback {
public:
  SpokenPlayback(const SpokenPart& part, int64_t ms, int64_t fileEndMs);
  ~SpokenPlayback();
  int64_t PositionMs() const;
  bool Preparing() const;
  bool Ended() const;
  bool Failed() const;
private:
  struct Stream;
  std::unique_ptr<Stream> stream;
};
}
