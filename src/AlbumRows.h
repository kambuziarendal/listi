// SPDX-License-Identifier: MIT
#pragma once
#include "Album.h"
#include "FolderPlaylist.h"
#include "NameFilter.h"
#include <algorithm>
#include <optional>
#include <tuple>

namespace Listi {
// Build from one ReadAlbum result. Own display and playback metadata, never artwork.
struct AlbumRow {
  SpokenPart part;
  std::string artist, album;
  int64_t durationMs;
  bool fileOnly = false;
  bool directory = false;
  size_t spokenGroup = 0; // Session-local; never persisted as a file identity.
};

enum class AlbumOrder { Original, Number, Title, Artist, Album, Duration };

inline void SortAlbumRows(std::vector<AlbumRow>& rows, AlbumOrder order, bool descending) {
  auto less = [order](const AlbumRow& a, const AlbumRow& b) {
    switch (order) {
      case AlbumOrder::Number:
        return std::tie(a.part.disc, a.part.track) < std::tie(b.part.disc, b.part.track);
      case AlbumOrder::Title: return a.part.title < b.part.title;
      case AlbumOrder::Artist: return a.artist < b.artist;
      case AlbumOrder::Album: return a.album < b.album;
      case AlbumOrder::Duration: return a.durationMs < b.durationMs;
      default: return false;
    }
  };
  if (order != AlbumOrder::Original)
    std::stable_sort(rows.begin(), rows.end(), [&](const auto& a, const auto& b) {
      return descending ? less(b,a) : less(a,b);
    });
}

inline std::vector<AlbumRow> AlbumRows(const Album& source, const std::string& artist,
    const std::string& album, const std::string& query, AlbumOrder order, bool descending) {
  std::vector<AlbumRow> rows;
  const auto needle = FoldName(query);
  auto matches = [&](const std::string& field) {
    return FoldName(field).find(needle) != std::string::npos;
  };
  for (const auto& track : source.tracks) {
    const auto& tags = track.tags;
    const auto& file = track.source;
    if ((!artist.empty() && tags.artist != artist) || (!album.empty() && tags.album != album))
      continue;
    auto title = tags.title.empty() ? file.path.substr(file.path.rfind('/') + 1) : tags.title;
    if (!needle.empty() && !matches(title) && !matches(tags.artist) && !matches(tags.album))
      continue;
    rows.push_back({{file.path, file.stamp, std::move(title), tags.date, tags.disc, tags.track},
                    tags.artist, tags.album, tags.durationMs, track.format == "File"});
  }
  SortAlbumRows(rows, order, descending);
  return rows;
}

// The click and the active-track notification both carry the original file stamp.
inline bool SameAlbumRow(const AlbumRow& row, const MusicSource& source) {
  return row.part.path == source.path && row.part.stamp == source.stamp;
}

// Row numbers are local to a single sort/filter result, not playback identities.
inline std::optional<size_t> ActiveAlbumRow(const std::vector<AlbumRow>& rows,
                                            const SpokenPart& playing) {
  if (playing.path.empty() || playing.stamp.empty()) return {};
  const MusicSource source{playing.path, playing.stamp};
  std::optional<size_t> match;
  for (size_t i = 0; i < rows.size(); ++i) {
    if (!SameAlbumRow(rows[i], source)) continue;
    if (match) return {}; // Never guess between duplicate occurrences.
    match = i;
  }
  return match;
}

inline std::optional<FolderPlaylist> AlbumQueue(const std::vector<AlbumRow>& rows,
                                               size_t selected, const MusicSource& clicked) {
  if (selected >= rows.size() || !SameAlbumRow(rows[selected], clicked)) return {};
  FolderPlaylist result;
  if (rows[selected].fileOnly) return {};
  result.tracks.reserve(rows.size());
  for (size_t i=0; i<rows.size(); ++i) {
    const auto& row = rows[i];
    if (row.fileOnly) continue;
    if (i == selected) result.index = result.tracks.size();
    if (row.part.path.empty() || row.part.path.front() != '/' || row.part.stamp.empty()) return {};
    result.tracks.push_back(row.part);
  }
  return result;
}
}
