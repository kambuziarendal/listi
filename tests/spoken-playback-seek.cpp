// SPDX-License-Identifier: MIT
// The checked-in Vorbis file contains 24 seconds of synthesized notes. At 22 s
// Haiku's uncorrected time seek played PCM from 14.075 s. Optional arguments:
// spoken-playback-seek path duration_ms bookmark_ms (e.g. 304000 260000).
#include "MusicRecognitionStore.h"
#include "SpokenPlaybackSource.h"
#include <Application.h>
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <vector>

using namespace Listi;

static void Check(const SpokenPart& part, int64_t duration, int64_t mark) {
  SpokenPlaybackSource full;
  const auto format = full.Open(part, 0, duration);
  const size_t channels = format.channel_count;
  const size_t frameSize = sizeof(int16_t) * channels;
  std::vector<int16_t> packet(format.buffer_size / sizeof(int16_t)), baseline, resumedAudio;
  while (!full.ended && !full.failed) {
    const auto n = full.Render(packet.data(), format.buffer_size);
    baseline.insert(baseline.end(), packet.begin(), packet.begin() + n / sizeof(int16_t));
  }
  assert(!full.failed && std::abs(full.PositionMs() - duration) < 60);

  SpokenPlaybackSource resumed;
  resumed.Open(part, mark, duration);
  std::atomic<bool> cancelled{true};
  if (resumed.NeedsPreroll()) {
    resumed.Prepare(cancelled);
    assert(resumed.NeedsPreroll() && resumed.PositionMs() == mark && !resumed.failed);
  }
  cancelled = false;
  resumed.Prepare(cancelled);
  assert(!resumed.NeedsPreroll() && !resumed.failed);
  while (!resumed.ended && !resumed.failed) {
    const auto n = resumed.Render(packet.data(), format.buffer_size);
    resumedAudio.insert(resumedAudio.end(), packet.begin(), packet.begin() + n / sizeof(int16_t));
    assert(resumed.PositionMs() <= duration);
  }
  assert(!resumed.failed && std::abs(resumed.PositionMs() - duration) < 60);
  const size_t offset = std::llround(mark * double(format.frame_rate) / 1000) * channels;
  if (mark < 30000) {
    // This 24 s Vorbis fixture has exactly 529200 playable mono frames. A
    // Media Kit buffer can include another 336 frames of encoder padding.
    if (duration == 24000 && channels == 1 && format.frame_rate == 22050)
      assert(baseline.size() == 529200);
    assert(baseline.size() == offset + resumedAudio.size());
    assert(std::equal(resumedAudio.begin(), resumedAudio.end(), baseline.begin() + offset));
    printf("PASS sample-exact Ogg resume at %lld ms\n", static_cast<long long>(mark));
    return;
  }

  // A packet-anchored seek may differ by at most one output buffer. Compare
  // a full second of decoded samples, after the first half-second of priming.
  const size_t halfSecond = std::llround(double(format.frame_rate)/2) * channels;
  const size_t sampleCount = halfSecond*2;
  const int tolerance = static_cast<int>(format.buffer_size/frameSize);
  assert(resumedAudio.size() >= halfSecond + sampleCount);
  bool aligned = false;
  for (int frames = -tolerance; frames <= tolerance && !aligned; ++frames) {
    const auto start = static_cast<int64_t>(offset + halfSecond) + frames * static_cast<int64_t>(channels);
    if (start < 0 || start + sampleCount > baseline.size()) continue;
    double error = 0, energy = 0;
    for (size_t i = 0; i < sampleCount; ++i) {
      const double a = resumedAudio[halfSecond + i], b = baseline[start + i];
      error += (a-b)*(a-b);
      energy += b*b;
    }
    if (energy > 0 && error/energy < 0.0001) {
      printf("PASS long Ogg resume at %lld ms within %d PCM frames of sequential audio\n",
             static_cast<long long>(mark), frames);
      aligned = true;
    }
  }
  assert(aligned);
}

int main(int argc, char** argv) {
  BApplication app("application/x-vnd.Listi-spoken-seek-test");
  assert(argc == 1 || argc == 4);
  SpokenPart part;
  part.path = std::filesystem::canonical(argc == 4 ? argv[1] : "tests/spoken-playback-vorbis.ogg");
  struct stat info{};
  assert(lstat(part.path.c_str(), &info) == 0);
  part.stamp = MusicFileStamp(info);
  if (argc == 4) {
    Check(part, std::stoll(argv[2]), std::stoll(argv[3]));
  } else {
    Check(part, 24000, 12500);
    Check(part, 24000, 22000);
  }
}
