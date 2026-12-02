// SPDX-License-Identifier: MIT
#pragma once

#include "MusicTags.h"
#include <functional>
#include <string>
#include <sys/stat.h>
#include <vector>

namespace Listi {
std::string MusicFileStamp(const struct stat& file);

struct MusicSource {
  std::string path;
  std::string stamp;
};
struct MusicChoice {
  MusicSource source;
  MusicTags tags;
};

// A selection is either individual tracks in panel order or one local album
// directory. A result is bound to the source observed before lookup.
std::vector<MusicSource> ExpandMusicSelection(const std::vector<std::string>& paths,
    const std::function<bool()>& cancelled = {});
MusicTags RecognizedMusicTags(const std::string& path, const struct stat& file);
void SaveRecognizedMusic(const std::vector<MusicChoice>& choices);
}
