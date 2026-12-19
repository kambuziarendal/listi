// SPDX-License-Identifier: MIT
#include "SpokenPlayback.h"
#include "SpokenPlaybackSource.h"
#include "MusicRecognitionStore.h"
#include "AudioMetadata.h"
#include <File.h>
#include <MediaFile.h>
#include <MediaRoster.h>
#include <MediaTrack.h>
#include <SoundPlayer.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <fcntl.h>
#include <limits>
#include <stdexcept>
#include <thread>

namespace Listi {
bool SpokenPlaybackSource::NextPacket() {
  int64 frames = packet.size() / frameBytes;
  const auto read = track->ReadFrames(packet.data(), &frames);
  if (frames < 0 || frames > static_cast<int64>(packet.size()/frameBytes) ||
      (read != B_OK && read != B_LAST_BUFFER_ERROR)) {
    failed = true;
    return false;
  }
  offset = 0;
  available = frames * frameBytes;
  if (!available) ended = true;
  return available != 0;
}

void SpokenPlaybackSource::Prepare(const std::atomic<bool>& cancelled) {
  while (discardFrames > 0 && !cancelled) {
    if (!NextPacket()) {
      failed = true; // EOF before the bookmark is not playback completion.
      return;
    }
    const auto skip = std::min<int64_t>(discardFrames, available/frameBytes);
    discardFrames -= skip;
    offset = skip * frameBytes;
  }
}

size_t SpokenPlaybackSource::Render(void* dst, size_t count, const std::atomic<bool>* cancelled) {
  auto* data = static_cast<uint8_t*>(dst);
  size_t copied = 0;
  while (count >= frameBytes && !ended && !failed) {
    // A callback may span many packets. Do not start another blocking read
    // after cancellation, or consume a packet returned by a stale read.
    if (cancelled && *cancelled) break;
    if (offset == available) {
      if (!NextPacket()) break;
      if (cancelled && *cancelled) break;
    }
    size_t frames = std::min(count, available - offset) / frameBytes;
    if (framesRemaining >= 0 && frames > static_cast<uint64_t>(framesRemaining))
      frames = static_cast<size_t>(framesRemaining);
    const auto bytes = frames * frameBytes;
    std::memcpy(data + copied, packet.data() + offset, bytes);
    offset += bytes;
    copied += bytes;
    count -= bytes;
    playedFrames += frames;
    if (framesRemaining >= 0) {
      framesRemaining -= frames;
      if (!framesRemaining) ended = true;
    }
  }
  return copied;
}

int64_t SpokenPlaybackSource::PositionMs() const {
  const auto position = startMs + static_cast<int64_t>(1000.0 * playedFrames.load() / rate);
  return endMs > 0 ? std::min(position, endMs) : position;
}

media_raw_audio_format SpokenPlaybackSource::OpenTrack() {
  // Recreate rather than re-seek the extractor when a probed timestamp cannot
  // be trusted. The pinned BFile still identifies the same local source.
  media.reset();
  track = nullptr;
  if (input.Seek(0, SEEK_SET) < 0) throw std::runtime_error("Cannot rewind the audio source.");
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
  return audio;
}

namespace {
// Ogg seeking can land on an earlier page even though SeekToTime reports the
// requested time. The encoded packet timestamps describe that page. Vorbis
// reconstructs audio by overlapping adjacent packets; Opus starts at packet 0.
bool SeekOggPage(BMediaTrack& track, bigtime_t request, bool vorbis, bigtime_t& anchor) {
  bigtime_t seek = request;
  if (track.SeekToTime(&seek, B_MEDIA_SEEK_CLOSEST_BACKWARD) != B_OK) return false;
  bigtime_t first = 0;
  for (int i = 0; i < (vorbis ? 2 : 1); ++i) {
    char* bytes = nullptr;
    int32 count = 0;
    media_header header{};
    if (track.ReadChunk(&bytes, &count, &header) != B_OK || !bytes || count <= 0) return false;
    anchor = header.start_time;
    if (i && (anchor <= first || anchor - first > 1000000)) return false;
    first = anchor;
  }
  if (anchor < 0 || anchor > request) return false;
  bigtime_t repeat = request;
  return track.SeekToTime(&repeat, B_MEDIA_SEEK_CLOSEST_BACKWARD) == B_OK && repeat == seek;
}
}

media_raw_audio_format SpokenPlaybackSource::Open(const SpokenPart& part, int64_t ms, int64_t fileEndMs) {
  if (input.SetTo(part.path.c_str(), B_READ_ONLY | O_NONBLOCK | O_NOFOLLOW) != B_OK)
    throw std::runtime_error("Cannot open this local file.");
  struct stat st{};
  if (input.GetStat(&st) != B_OK || MusicFileStamp(st) != part.stamp || !SameSpokenFile(part))
    throw std::runtime_error("This file changed. Reopen the library.");
  auto audio = OpenTrack();
  if (ms < 0 || ms > std::numeric_limits<int64_t>::max()/1000 ||
      (track->Duration() > 0 && ms*1000 >= track->Duration()))
    throw std::runtime_error("Choose a position before the end of the file.");
  startMs = ms;
  char magic[4];
  const bool ogg = input.ReadAt(0, magic, sizeof(magic)) == sizeof(magic) && !memcmp(magic, "OggS", 4);
  AudioMetadata oggInfo;
  if (ogg) oggInfo = ReadAudioMetadata(part.path, st);
  if (ms > 0 && ogg) {
    // Haiku's Ogg extractor can report the requested time while supplying
    // PCM from an earlier page. Count decoded frames instead of trusting it.
    bigtime_t anchor = 0;
    // Short jumps are cheap and sample exact when decoded from the start.
    // Do not decode hours of audio just to resume a long chapter.
    if (ms >= 30000) {
      const auto& kind = oggInfo.format;
      if (kind == "Ogg Vorbis" || kind == "Ogg Opus") {
        if (!SeekOggPage(*track, ms * 1000, kind == "Ogg Vorbis", anchor)) {
          audio = OpenTrack();
          anchor = 0;
        }
      }
    }
    discardFrames = std::llround((ms * 1000 - anchor) * rate / 1000000);
  } else if (ms > 0) {
    bigtime_t actual = ms*1000;
    if (track->SeekToTime(&actual, B_MEDIA_SEEK_CLOSEST_BACKWARD) != B_OK || actual < 0 ||
        actual + 2000000 < ms*1000 || actual > ms*1000 + 100000)
      throw std::runtime_error("The decoder could not seek to that listening position.");
    if (actual < ms*1000) discardFrames = std::llround((ms*1000 - actual)*rate/1000000);
    else startMs = actual/1000;
  }
  // The decoder may return padding beyond the final Ogg granule, then an
  // error instead of EOF. Stop at the sample boundary, not a rounded GUI time.
  if (oggInfo.playableFrames > 0 && oggInfo.playableRate == rate) {
    const auto startFrame = std::llround(ms * rate / 1000.0);
    if (startFrame >= oggInfo.playableFrames)
      throw std::runtime_error("Choose a position before the end of the file.");
    framesRemaining = oggInfo.playableFrames - startFrame;
  } else {
    framesRemaining = -1;
  }
  endMs = fileEndMs > 0 ? fileEndMs : track->Duration() / 1000;
  return audio;
}

struct SpokenPlayback::Stream {
  SpokenPlaybackSource source;
  std::atomic<bool> preparing{false}, paused{false};
  std::shared_ptr<std::atomic_bool> cancelled = std::make_shared<std::atomic_bool>(false);
  std::thread preroll;
  std::unique_ptr<BSoundPlayer> output;

  ~Stream() {
    *cancelled = true;
    if (preroll.joinable()) preroll.join();
    if (output) output->Stop(true, true);
    output.reset();
  }
  static void Fill(void* cookie, void* dst, size_t count, const media_raw_audio_format&) {
    auto& stream = *static_cast<Stream*>(cookie);
    const auto bytes = stream.paused || stream.preparing || *stream.cancelled
        ? 0 : stream.source.Render(dst, count, stream.cancelled.get());
    if (*stream.cancelled) {
      std::memset(dst, 0, count);
      return;
    }
    std::memset(static_cast<uint8_t*>(dst) + bytes, 0, count - bytes);
  }
  void Open(const SpokenPart& part, int64_t ms, int64_t fileEndMs) {
    auto audio = source.Open(part, ms, fileEndMs);
    preparing = source.NeedsPreroll();
    media_node node{};
    auto* roster = BMediaRoster::Roster();
    if (!roster || roster->GetAudioOutput(&node) != B_OK)
      throw AudioOutputError("No audio output is available.");
    roster->ReleaseNode(node);
    output = std::make_unique<BSoundPlayer>(&audio, "Listi spoken audio", Fill, nullptr, this);
    if (output->InitCheck() != B_OK || output->Start() != B_OK)
      throw AudioOutputError("Could not start audio output.");
    if (preparing) {
      preroll = std::thread([this] {
        source.Prepare(*cancelled);
        preparing = false;
      });
    }
    output->SetHasData(true);
  }
};
SpokenPlayback::SpokenPlayback(const SpokenPart& part, int64_t ms, int64_t fileEndMs, bool paused)
    : stream(new Stream) {
  stream->paused = paused;
  stream->Open(part, ms, fileEndMs);
}
SpokenPlayback::~SpokenPlayback() = default;
int64_t SpokenPlayback::DurationMs() const { return stream->source.DurationMs(); }
int64_t SpokenPlayback::PositionMs() const { return stream->source.PositionMs(); }
void SpokenPlayback::Pause(bool paused) { stream->paused = paused; }
std::shared_ptr<std::atomic_bool> SpokenPlayback::Cancellation() const { return stream->cancelled; }
bool SpokenPlayback::Preparing() const { return stream->preparing; }
bool SpokenPlayback::Ended() const { return stream->source.ended; }
bool SpokenPlayback::Failed() const { return stream->source.failed; }
}
