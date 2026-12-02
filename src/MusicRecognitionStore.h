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
// The release can be known without knowing which occurrence of a recording
// matches this file. The latter requires a distinct MusicBrainz release-track ID.
struct MusicEditionSelection {
  std::string releaseId, trackId;
  int disc = 0, position = 0;
};
std::string CanonicalMusicBrainzId(const std::string &id);
struct MusicChoice {
  MusicSource source;
  MusicTags tags;
  MusicEditionSelection edition{};
};

// A selection is either individual tracks in panel order or one local album
// directory. A result is bound to the source observed before lookup.
std::vector<MusicSource> ExpandMusicSelection(const std::vector<std::string>& paths,
    const std::function<bool()>& cancelled = {});
MusicEditionSelection RecognizedMusicEdition(const std::string& path, const struct stat& file);
MusicTags RecognizedMusicTags(const std::string& path, const struct stat& file);
// One private-store snapshot; all expected revisions must still select this release.
bool MusicSourcesUseRelease(const std::vector<MusicSource>& sources, const std::string& release);
void SaveRecognizedMusic(const std::vector<MusicChoice>& choices);
// Do not write stale or superseded choices. Advance the private choice only to
// the revision returned by the verified metadata writer, never a later revision.
void ApplyRecognizedMusicAttributes(const MusicChoice &expected,
                                    const std::function<struct stat()> &write);
}
