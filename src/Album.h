// SPDX-License-Identifier: MIT
#pragma once
#include "MusicRecognitionStore.h"
#include "AlbumEdition.h"

namespace Listi {
struct AlbumTrack {
  MusicSource source;
  MusicTags tags;
  std::string format;
  MusicEditionSelection edition{};
  bool flacReadError = false;
};
struct Album {
  std::vector<AlbumTrack> tracks;
  std::vector<uint8_t> cover, embeddedFallback;
  bool largeCover = false;
  bool coverCandidate = false;
  bool embeddedCoverCandidate = false;
};

Album ReadAlbum(const std::string &folder);
// The panel can display file-only entries. Never export these as an album.
Album ReadPanelAlbum(const std::string &folder);
struct TransferControl;
Album ReadPanelAlbum(const std::string &folder, const TransferControl &control);
bool IsPanelBook(const std::string& path);
bool IsPanelFileOnly(const std::string& path);
// These ranges are one album or disc group in ReadAlbum's display order.
std::string AlbumArtistStatus(const std::vector<AlbumTrack> &tracks, size_t begin, size_t end);
std::string DiscNumberingStatus(const std::vector<AlbumTrack> &tracks, size_t begin, size_t end);
// A single saved release can be known even when some local files have no match.
std::string AlbumReleaseId(const std::vector<AlbumTrack> &tracks, bool &mixed);
std::string CompareAlbumEdition(const std::vector<AlbumTrack> &local,
                                const AlbumEditionReply &reply);
void ExportAlbumPlaylist(const std::vector<AlbumTrack> &selected, const std::string &destination);
}
