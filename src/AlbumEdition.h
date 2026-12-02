// SPDX-License-Identifier: MIT
#pragma once
#include <atomic>
#include <cstdint>
#include <string>
#include <vector>

namespace Listi {
struct EditionTrack {
  std::string id, title;
  int disc = 0, position = 0;
};

struct AlbumEditionReply {
  std::string releaseId;
  bool complete = false;
  std::vector<EditionTrack> tracks;
  std::string listStatus, coverStatus;
  std::vector<uint8_t> cover;
};

// Explicit action only. The optional picture and track list have independent
// outcomes; neither a partial list nor a failed lookup is evidence of absence.
AlbumEditionReply LookupAlbumEdition(const std::string &releaseId, bool fetchCover,
                                     const std::atomic<bool> &cancel);
}
