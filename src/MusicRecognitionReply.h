// SPDX-License-Identifier: MIT
#pragma once

#include "MusicLookupProcess.h"
#include "MusicRecognitionStore.h"

namespace Listi {
struct MusicRecording {
  std::string id;
  MusicTags tags;
};
struct MusicRelease {
  std::string id, title, artist, year, country;
  std::vector<MusicEditionSelection> editions;
  std::vector<MusicTags> tracks; // In input order, independent of service order.
};
struct MusicResults {
  std::vector<MusicSource> sources;
  std::vector<std::vector<MusicRecording>> matches;
  std::vector<MusicRelease> releases;
};
std::string MusicRequest(const std::vector<MusicSource>& sources,
                         const std::string& client, const std::string& user);
MusicResults ReadMusicReply(std::vector<MusicSource> sources, const MusicLookupReply& reply);
}
