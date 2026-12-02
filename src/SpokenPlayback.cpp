// SPDX-License-Identifier: MIT
#include "SpokenPlayback.h"
#include "MusicRecognitionStore.h"
#include <File.h>
#include <MediaFile.h>
#include <MediaRoster.h>
#include <MediaTrack.h>
#include <SoundPlayer.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <limits>
#include <stdexcept>

namespace Listi {
struct SpokenPlayback::Stream {
  BFile input;
  std::unique_ptr<BMediaFile> media;
  BMediaTrack* track = nullptr;
  std::vector<uint8_t> packet;
  size_t offset = 0, available = 0, frameBytes = 0;
  int64_t discardFrames = 0;
  double rate = 0;
  int64_t startMs = 0;
  std::atomic<int64_t> playedFrames{0};
  std::atomic<bool> ended{false}, failed{false};
  std::unique_ptr<BSoundPlayer> output;

  ~Stream() {
    if (output) output->Stop(true, true);
    output.reset();
  }
  static void Fill(void* cookie, void* dst, size_t count, const media_raw_audio_format&) {
    static_cast<Stream*>(cookie)->Render(static_cast<uint8_t*>(dst), count);
  }
  void Render(uint8_t* dst, size_t count) {
    std::memset(dst, 0, count);
    while (count >= frameBytes && !ended && !failed) {
      if (offset == available) {
        int64 frames = packet.size() / frameBytes;
        status_t read = track->ReadFrames(packet.data(), &frames);
        if (frames < 0 || frames > static_cast<int64>(packet.size()/frameBytes) ||
            (read != B_OK && read != B_LAST_BUFFER_ERROR)) { failed = true; break; }
        if (!frames) { ended = true; break; }
        const auto skip = std::min<int64_t>(discardFrames, frames);
        discardFrames -= skip;
        offset = skip * frameBytes;
        available = frames * frameBytes;
      }
      const size_t n = std::min(count - count%frameBytes, available - offset);
      std::memcpy(dst, packet.data() + offset, n);
      offset += n; dst += n; count -= n;
      playedFrames += n / frameBytes;
    }
  }
  void Open(const SpokenPart& part, int64_t ms) {
    if (input.SetTo(part.path.c_str(), B_READ_ONLY) != B_OK)
      throw std::runtime_error("Cannot open this local file.");
    struct stat st{};
    if (input.GetStat(&st) != B_OK || MusicFileStamp(st) != part.stamp || !SameSpokenFile(part))
      throw std::runtime_error("This file changed. Reopen the library.");
    media = std::make_unique<BMediaFile>(&input);
    if (media->InitCheck() != B_OK) throw std::runtime_error("Haiku cannot open this audio file.");
    media_format format{};
    for (int32 i = 0; i < media->CountTracks() && i < 128; ++i) {
      auto* candidate = media->TrackAt(i);
      if (!candidate) continue;
      media_format encoded{};
      if (candidate->EncodedFormat(&encoded) == B_OK &&
          (encoded.type == B_MEDIA_ENCODED_AUDIO || encoded.type == B_MEDIA_RAW_AUDIO)) {
        format = {};
        format.type = B_MEDIA_RAW_AUDIO;
        format.u.raw_audio.format = media_raw_audio_format::B_AUDIO_SHORT;
        format.u.raw_audio.byte_order = B_MEDIA_HOST_ENDIAN;
        if (candidate->DecodedFormat(&format) == B_OK &&
            format.u.raw_audio.format == media_raw_audio_format::B_AUDIO_SHORT &&
            format.u.raw_audio.byte_order == B_MEDIA_HOST_ENDIAN) {
          track = candidate;
          break;
        }
      }
      media->ReleaseTrack(candidate);
    }
    if (!track) throw std::runtime_error("No installed decoder can play this file.");
    const auto& audio = format.u.raw_audio;
    rate = audio.frame_rate;
    frameBytes = 2 * audio.channel_count;
    if (!std::isfinite(rate) || rate < 1 || rate > 384000 || !frameBytes || frameBytes > 64 ||
        audio.buffer_size < frameBytes || audio.buffer_size > 4*1024*1024)
      throw std::runtime_error("Unsupported audio output format.");
    packet.resize(audio.buffer_size);
    if (ms < 0 || ms > std::numeric_limits<int64_t>::max()/1000 ||
        (track->Duration() > 0 && ms*1000 >= track->Duration()))
      throw std::runtime_error("Choose a position before the end of the file.");
    startMs = ms;
    if (ms > 0) {
      bigtime_t actual = ms*1000;
      if (track->SeekToTime(&actual, B_MEDIA_SEEK_CLOSEST_BACKWARD) != B_OK || actual < 0 ||
          actual + 2000000 < ms*1000 || actual > ms*1000 + 100000)
        throw std::runtime_error("The decoder could not seek to that listening position.");
      if (actual < ms*1000) discardFrames = std::llround((ms*1000 - actual)*rate/1000000);
      else startMs = actual/1000;
    }
    media_node node{};
    auto* roster = BMediaRoster::Roster();
    if (!roster || roster->GetAudioOutput(&node) != B_OK)
      throw std::runtime_error("No audio output is available. You can still save a bookmark.");
    roster->ReleaseNode(node);
    output = std::make_unique<BSoundPlayer>(&audio, "Listi spoken audio", Fill, nullptr, this);
    if (output->InitCheck() != B_OK || output->Start() != B_OK)
      throw std::runtime_error("Could not start audio output.");
    output->SetHasData(true);
  }
};
SpokenPlayback::SpokenPlayback(const SpokenPart& part, int64_t ms) : stream(new Stream) {
  stream->Open(part, ms);
}
SpokenPlayback::~SpokenPlayback() = default;
int64_t SpokenPlayback::PositionMs() const {
  return stream->startMs + static_cast<int64_t>(1000.0 * stream->playedFrames.load() / stream->rate);
}
bool SpokenPlayback::Ended() const { return stream->ended; }
bool SpokenPlayback::Failed() const { return stream->failed; }
}
