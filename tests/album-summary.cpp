// SPDX-License-Identifier: MIT
#include "AlbumSummary.h"
#include <cassert>
#include <cstdio>
int main() {
  using namespace Listi;
  Album album;
  auto read = [&]{ return SummarizeAlbum(album, "/samples/Øya/"); };
  assert(read().title == "Øya" && read().artist.empty());
  album.tracks.resize(2);
  for (auto& track : album.tracks) {
    track.tags.album = "Natt";
    track.tags.artist = "Åse";
  }
  assert(read().title == "Natt" && read().artist == "Åse");
  album.tracks.back().tags.artist = "Ada";
  assert(read().artist.empty());
  for (auto& track : album.tracks) track.tags.albumArtist = "Duo";
  assert(read().artist == "Duo");
  album.tracks.back().tags.album = "Dag";
  assert(read().title == "Øya");
  album.tracks.front().tags.album.clear();
  assert(read().title == "Øya");
  assert(SummarizeAlbum(album, "/").title == "/");
  puts("PASS folder fallback, mixed albums, shared and mixed artists, compilation");
}
