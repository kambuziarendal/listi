// SPDX-License-Identifier: MIT
#pragma once
#include "MusicRecognitionStore.h"

namespace Listi {
struct AlbumTrack {
  MusicSource source;
  MusicTags tags;
  std::string format;
};
struct Album {
  std::vector<AlbumTrack> tracks;
  std::vector<uint8_t> cover;
};

Album ReadAlbum(const std::string &folder);
void ExportAlbumPlaylist(const std::vector<AlbumTrack> &selected, const std::string &destination);
}
