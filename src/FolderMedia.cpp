// SPDX-License-Identifier: MIT
#include "FolderMedia.h"
#include "VideoFrameTime.h"
#include "InspectorContent.h"
#include "MusicRecognitionStore.h"
#include <algorithm>
#include <fcntl.h>

namespace Listi {
FolderMedia::FolderMedia(const SpokenPart& part, int64_t ms, bool hold)
  : clockPosition(ms), paused(hold) {
  bool hasAudio = false;
  struct stat st{};
  if (input.SetTo(part.path.c_str(), B_READ_ONLY | O_NONBLOCK | O_NOFOLLOW) != B_OK ||
      input.GetStat(&st) != B_OK || MusicFileStamp(st) != part.stamp || !SameSpokenFile(part))
    throw std::runtime_error("Media file changed");
  media = std::make_unique<BMediaFile>(&input);
  const int32 count = media->InitCheck() == B_OK ? media->CountTracks() : 0;
  for (int32 i = 0; i < count && i < 128; ++i) {
    auto* track = media->TrackAt(i);
    if (!track) continue;
    media_format format{};
    if (track->EncodedFormat(&format) == B_OK) {
      hasAudio |= format.type == B_MEDIA_RAW_AUDIO || format.type == B_MEDIA_ENCODED_AUDIO;
      if (!video && (format.type == B_MEDIA_RAW_VIDEO || format.type == B_MEDIA_ENCODED_VIDEO)
          && Inspector::DecodeVideoFormat(*track, format)) {
        video = track;
        display = format.u.raw_video.display;
        frameRate = format.u.raw_video.field_rate;
        duration = video->Duration()/1000;
        continue;
      }
    }
    media->ReleaseTrack(track);
  }
  if (video && ms > 0) {
    bigtime_t target = ms*1000;
    if (video->SeekToTime(&target, B_MEDIA_SEEK_CLOSEST_BACKWARD) != B_OK)
      throw std::runtime_error("Cannot seek in this video");
  }
  if (!video && !hasAudio) throw std::runtime_error("No decodable media track");
  if (video) UpdatePicture();
  if (hasAudio) {
    // Audio owns its own checked input. Retain the media reader only for video.
    if (!video) {
      media.reset();
      input.Unset();
    }
    audio = std::make_unique<SpokenPlayback>(part, ms, 0, hold);
    duration = std::max(duration, audio->DurationMs());
  }
  // Silent video shares the playback worker too. Give it the same stop
  // semantics as audio once the muted open has returned to the owner.
  cancelled = audio ? audio->Cancellation() : std::make_shared<std::atomic_bool>(false);
  clockStart = system_time();
}

int64_t FolderMedia::PositionMs() const {
  if (audio && !audio->Ended()) return audio->PositionMs();
  return clockPosition + (paused || !clockStart ? 0 : (system_time()-clockStart)/1000);
}

void FolderMedia::Pause(bool value) {
  clockPosition = PositionMs();
  clockStart = system_time();
  if (audio) audio->Pause(value);
  paused = value;
}

void FolderMedia::UpdatePicture() {
  if (audio && !audio->Ended()) {
    clockPosition = audio->PositionMs();
    clockStart = system_time();
  }
  if (!video || videoDone) return;
  const auto target = PositionMs()*1000;
  // Decode in presentation order against the audio clock (monotonic for silent
  // tracks). Bound work after a long GOP seek so controls stay responsive.
  for (int i = 0; i < 12; ++i) {
    if (!pending) {
      if (cancelled && *cancelled) return;
      const auto frame = video->CurrentFrame();
      if (cancelled && *cancelled) return;
      pending = Inspector::ReadVideoFrame(*video, display, &pendingTime);
      if (cancelled && *cancelled) return;
      if (!pending) {
        if (!picture) throw std::runtime_error("Cannot decode the first video frame");
        videoDone = true;
        break;
      }
      pendingTime = VideoFrameTime(pendingTime, frame, frameRate);
    }
    if (picture && pendingTime > target) break;
    picture = std::move(pending);
  }
}

bool FolderMedia::Ended() const {
  return (!audio || audio->Ended()) && (!video || (videoDone && PositionMs() >= duration));
}
}
