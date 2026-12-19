// SPDX-License-Identifier: MIT
#pragma once
#include "SpokenPlayback.h"
#include <Bitmap.h>
#include <File.h>
#include <MediaFile.h>
#include <MediaTrack.h>

namespace Listi {
class FolderMedia {
public:
  FolderMedia(const SpokenPart&, int64_t position, bool paused);
  void Pause(bool value);
  std::shared_ptr<std::atomic_bool> Cancellation() const {
    return cancelled;
  }
  void UpdatePicture();
  bool HasVideo() const { return video != nullptr; }
  std::shared_ptr<BBitmap> Picture() const { return picture; }
  int64_t PositionMs() const;
  int64_t DurationMs() const { return duration; }
  bool Failed() const { return audio && audio->Failed(); }
  bool Ended() const;
private:
  BFile input;
  std::unique_ptr<BMediaFile> media;
  BMediaTrack* video = nullptr;
  double frameRate = 0;
  media_video_display_info display{};
  std::shared_ptr<BBitmap> picture, pending;
  bigtime_t pendingTime = 0;
  std::unique_ptr<SpokenPlayback> audio;
  std::shared_ptr<std::atomic_bool> cancelled;
  int64_t duration = 0, clockPosition = 0;
  bigtime_t clockStart = 0;
  bool paused = false, videoDone = false;
};
}
