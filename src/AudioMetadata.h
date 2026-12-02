// SPDX-License-Identifier: MIT
#pragma once

#include "MusicTags.h"

namespace Listi {
struct AudioChapter {
  int64_t startMs = 0;
  std::string title;
};
struct AudioMetadata {
  MusicTags tags;
  std::string format, author, show, date;
  std::vector<AudioChapter> chapters;
  // Exact playable PCM extent from a matching final Ogg page; zero if unknown.
  int64_t playableFrames = 0;
  uint32_t playableRate = 0;
  bool valid = false;
  bool pictureSeen = false;
};

// Extension-based discovery only. ReadAudioMetadata separately checks the container.
bool IsExtendedAudioFilename(const std::string &path);
AudioMetadata ReadAudioMetadata(const std::string &path,
                                const struct stat &expected,
                                bool artwork = false);
}
