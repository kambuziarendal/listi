// SPDX-License-Identifier: MIT
#pragma once
#include <atomic>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace Listi {
struct SpokenPart {
  std::string path, stamp, title, date;
  int disc = 0, track = 0;
  int64_t startMs = 0, endMs = 0;
};
struct SpokenGroup {
  std::string key, title, creator;
  std::vector<SpokenPart> parts;
};
struct SpokenLibrary {
  std::vector<SpokenGroup> groups;
  size_t skipped = 0;
};
SpokenLibrary ReadSpokenLibrary(const std::string& folder, bool podcasts,
                                const std::atomic<bool>& cancelled);
enum class ListeningStatus { NotStarted, InProgress, Finished };
struct ListeningMark {
  std::string path, stamp;
  int64_t ms = 0;
  ListeningStatus status = ListeningStatus::NotStarted;
  int64_t revision = 0;
};
using ListeningMarks = std::map<std::string, ListeningMark>;
ListeningMarks LoadListeningMarks(const std::string& settingsFile);
void SaveListeningMark(const std::string& settingsFile, const std::string& key, ListeningMark& mark);
std::string EpisodeKey(const SpokenPart& part);
bool SameSpokenFile(const SpokenPart& part);
size_t SpokenPartAt(const SpokenGroup& group, const std::string& path, int64_t ms);
std::string SpokenTime(int64_t ms);
int64_t ParseSpokenTime(const std::string& text);
}
