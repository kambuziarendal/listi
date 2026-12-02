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
  bool coverCandidate = false;
};

Album ReadAlbum(const std::string &folder);
// These ranges are one album or disc group in ReadAlbum's display order.
std::string AlbumArtistStatus(const std::vector<AlbumTrack> &tracks, size_t begin, size_t end);
std::string DiscNumberingStatus(const std::vector<AlbumTrack> &tracks, size_t begin, size_t end);
void ExportAlbumPlaylist(const std::vector<AlbumTrack> &selected, const std::string &destination);
}
