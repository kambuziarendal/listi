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

static void Check(const SpokenPart& part, int64_t duration, int64_t mark, size_t playableFrames = 0) {
  SpokenPlaybackSource full;
  const auto format = full.Open(part, 0, duration);
  const size_t channels = format.channel_count;
  const size_t frameSize = sizeof(int16_t) * channels;
  std::vector<int16_t> packet(format.buffer_size / sizeof(int16_t)), baseline, resumedAudio;
  std::atomic<bool> stop{true};
  assert(full.Render(packet.data(), format.buffer_size, &stop) == 0);
  assert(full.PositionMs() == 0 && !full.ended && !full.failed);
  stop = false;
  while (!full.ended && !full.failed) {
    const auto n = full.Render(packet.data(), format.buffer_size, &stop);
    baseline.insert(baseline.end(), packet.begin(), packet.begin() + n / sizeof(int16_t));
  }
  assert(!full.failed && std::abs(full.PositionMs() - duration) < 60);
  if (playableFrames)
    assert(baseline.size() == playableFrames * channels);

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

static SpokenPart File(const char* path) {
  SpokenPart part;
  part.path = std::filesystem::canonical(path);
  struct stat info{};
  assert(lstat(part.path.c_str(), &info) == 0);
  part.stamp = MusicFileStamp(info);
  return part;
}

int main(int argc, char** argv) {
  BApplication app("application/x-vnd.Listi-spoken-seek-test");
  assert(argc == 1 || argc == 4);
  if (argc == 4) {
    Check(File(argv[1]), std::stoll(argv[2]), std::stoll(argv[3]));
  } else {
    // Media Kit can supply 336 padding frames after this fixture's final sample.
    const auto vorbis = File("tests/spoken-playback-vorbis.ogg");
    Check(vorbis, 24000, 12500, 529200);
    Check(vorbis, 24000, 22000, 529200);
    // 48 kHz mono sine, atrim=end_sample=96013, libopus @ 20 kb/s. The
    // final granule is 96325; subtract 312 pre-skip, not a rounded end time.
    Check(File("tests/spoken-playback-tail.opus"), 2000, 750, 96013);
  }
}
