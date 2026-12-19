// SPDX-License-Identifier: MIT
#pragma once
#include "MediaIndex.h"

namespace Listi {
// Explicit, immutable snapshots. No path, playback token, bookmark or volume handle.
struct MediaSnapshot {
  std::string folder;
  MediaFolderKind kind;
  std::vector<MediaIndex::Item> items;
};
void SaveMediaSnapshot(const std::string& settings, const std::string& sourceKey,
                       const MediaSnapshot& snapshot);
std::vector<MediaSnapshot> LoadMediaSnapshots(const std::string& settings, MediaFolderKind kind);
}
