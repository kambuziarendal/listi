// SPDX-License-Identifier: MIT
#pragma once
#include "SpokenLibrary.h"
#include <File.h>
#include <MediaFile.h>
#include <MediaTrack.h>
#include <atomic>
#include <memory>

namespace Listi {
// Decoder only; no sound device. Prepare hands its partially consumed packet
// to Render before the sound callback is allowed to read this object.
class SpokenPlaybackSource {
public:
  media_raw_audio_format Open(const SpokenPart& part, int64_t ms, int64_t fileEndMs);
  bool NeedsPreroll() const { return discardFrames != 0; }
  void Prepare(const std::atomic<bool>& cancelled);
  size_t Render(void* buffer, size_t count, const std::atomic<bool>* cancelled = nullptr);
  int64_t DurationMs() const { return endMs; }
  int64_t PositionMs() const;
  std::atomic<bool> ended{false}, failed{false};
private:
  bool NextPacket();
  media_raw_audio_format OpenTrack();
  BFile input;
  std::unique_ptr<BMediaFile> media;
  BMediaTrack* track = nullptr;
  std::vector<uint8_t> packet;
  size_t offset = 0, available = 0, frameBytes = 0;
  int64_t discardFrames = 0, startMs = 0, endMs = 0;
  int64_t framesRemaining = -1;
  double rate = 0;
  std::atomic<int64_t> playedFrames{0};
};
}
