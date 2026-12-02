// SPDX-License-Identifier: MIT
#pragma once
#include "SpokenPlayback.h"
#include <Bitmap.h>
#include <File.h>
#include <MediaFile.h>
#include <MediaTrack.h>

namespace Listi {
bool FolderVideoFilename(const std::string& name);
class FolderMedia {
public:
  FolderMedia(const SpokenPart&, int64_t position, bool paused);
  void Pause(bool value);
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
  media_video_display_info display{};
  std::shared_ptr<BBitmap> picture, pending;
  bigtime_t pendingTime = 0;
  std::unique_ptr<SpokenPlayback> audio;
  int64_t duration = 0, clockPosition = 0;
  bigtime_t clockStart = 0;
  bool paused = false, videoDone = false;
};
}
