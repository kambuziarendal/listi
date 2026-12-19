// SPDX-License-Identifier: MIT
#pragma once
#include "Album.h"

namespace Listi {
struct AlbumSummary {
  std::string title, artist;
};

// Summarize the whole folder, never a filtered subset or just the first track.
inline AlbumSummary SummarizeAlbum(const Album& album, const std::string& folder) {
  const auto end = folder.find_last_not_of('/');
  const auto leaf = end == std::string::npos ? folder :
      folder.substr(0, end + 1).substr(folder.rfind('/', end) + 1);
  if (album.tracks.empty()) return {leaf, {}};
  auto credit = [](const MusicTags& tags) -> const std::string& {
    return tags.albumArtist.empty() ? tags.artist : tags.albumArtist;
  };
  const auto& first = album.tracks.front().tags;
  AlbumSummary summary{first.album, credit(first)};
  for (const auto& track : album.tracks) {
    if (track.tags.album != summary.title) summary.title.clear();
    if (credit(track.tags) != summary.artist) summary.artist.clear();
  }
  if (summary.title.empty()) summary.title = leaf;
  return summary;
}
}
