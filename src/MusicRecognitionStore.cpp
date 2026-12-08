// SPDX-License-Identifier: MIT
#include "MusicRecognitionStore.h"
#include "ApplicationServices.h"
#include "MessageStore.h"

#include <algorithm>
#include <cerrno>
#include <dirent.h>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <stdexcept>

namespace Listi {
std::string CanonicalMusicBrainzId(const std::string &id)
{
  if (id.size() != 36) return {};
  std::string result = id;
  for (size_t i = 0; i < result.size(); ++i) {
    char &c = result[i];
    if (i == 8 || i == 13 || i == 18 || i == 23) {
      if (c != '-') return {};
    } else {
      if (c >= 'A' && c <= 'F') c += 'a' - 'A';
      if (!(c >= 'a' && c <= 'f') && !(c >= '0' && c <= '9')) return {};
    }
  }
  return result;
}

std::string MusicFileStamp(const struct stat& file)
{
  return std::to_string(file.st_dev) + ":" + std::to_string(file.st_ino) + ":" +
    std::to_string(file.st_size) + ":" + std::to_string(file.st_ctim.tv_sec) + ":" +
    std::to_string(file.st_ctim.tv_nsec) + ":" + std::to_string(file.st_mtim.tv_sec) +
    ":" + std::to_string(file.st_mtim.tv_nsec);
}

namespace {
using Choices = std::map<std::string, MusicChoice>;
constexpr size_t MaxTracks = 256;
std::mutex storeLock;
Choices cache;
bool loaded = false;

std::string StorePath() { return SettingsPath("Listi_music_recognition").String(); }

void Load()
{
  if (loaded) return;
  BMessage saved = LoadMessageStore(StorePath(), true);
  Choices entries;
  if (saved.what != 'none' && saved.what != 'mct1')
    throw std::runtime_error("Unrecognized music choices file.");
  BMessage row;
  for (int32 i = 0; saved.FindMessage("choice", i, &row) == B_OK; ++i) {
    const char *path, *stamp, *artist, *title, *album;
    int32 track;
    if (row.FindString("path", &path) != B_OK || row.FindString("stamp", &stamp) != B_OK ||
        row.FindString("artist", &artist) != B_OK || row.FindString("title", &title) != B_OK ||
        row.FindString("album", &album) != B_OK || row.FindInt32("track", &track) != B_OK)
      throw std::runtime_error("Invalid saved music choice.");
    MusicEditionSelection edition;
    edition.releaseId = CanonicalMusicBrainzId(row.GetString("release_id", ""));
    if (!edition.releaseId.empty()) {
      const auto id = CanonicalMusicBrainzId(row.GetString("release_track_id", ""));
      const int disc = row.GetInt32("disc", 0), position = row.GetInt32("position", 0);
      if (!id.empty() && disc > 0 && position > 0)
        edition = {edition.releaseId, id, disc, position};
    }
    entries[path] = {{path, stamp}, {artist, title, album, track}, std::move(edition)};
  }
  cache.swap(entries);
  loaded = true;
}

void Persist(Choices &updated) {
  BMessage saved('mct1');
  for (const auto& entry : updated) {
    const auto& choice = entry.second;
    BMessage row;
    const auto &edition = choice.edition;
    if (!edition.releaseId.empty() && row.AddString("release_id", edition.releaseId.c_str()) != B_OK)
      throw std::runtime_error("Could not save the chosen music edition.");
    if (!edition.trackId.empty() &&
        (row.AddString("release_track_id", edition.trackId.c_str()) != B_OK ||
         row.AddInt32("disc", edition.disc) != B_OK || row.AddInt32("position", edition.position) != B_OK))
      throw std::runtime_error("Could not save the chosen edition track.");
    if (row.AddString("path", choice.source.path.c_str()) != B_OK ||
        row.AddString("stamp", choice.source.stamp.c_str()) != B_OK ||
        row.AddString("artist", choice.tags.artist.c_str()) != B_OK ||
        row.AddString("title", choice.tags.title.c_str()) != B_OK ||
        row.AddString("album", choice.tags.album.c_str()) != B_OK ||
        row.AddInt32("track", choice.tags.track) != B_OK || saved.AddMessage("choice", &row) != B_OK)
      throw std::runtime_error("Could not prepare music choices for saving.");
  }
  try {
    SaveMessageStore(StorePath(), saved);
  } catch (const SettingsReplacedError&) {
    loaded = false;
    throw;
  }
  cache.swap(updated);
}

void RequireTrack(const std::string& path, const struct stat& file)
{
  if (path.empty() || path.front() != '/' || !IsMusicFilename(path) || !S_ISREG(file.st_mode))
    throw std::runtime_error("Select supported local music files, or one album folder.");
}
}

std::vector<MusicSource> ExpandMusicSelection(const std::vector<std::string>& paths,
    const std::function<bool()>& cancelled)
{
  if (paths.empty() || paths.size() > MaxTracks)
    throw std::runtime_error("Select one album folder or up to 256 tracks.");
  auto check = [&] { if (cancelled && cancelled()) throw std::runtime_error("Lookup canceled."); };
  std::vector<MusicSource> tracks;
  std::set<std::string> seen;
  auto add = [&](const std::string& path, const struct stat& file) {
    RequireTrack(path, file);
    if (tracks.size() >= MaxTracks) throw std::runtime_error("An album lookup supports up to 256 tracks.");
    if (!seen.insert(path).second) throw std::runtime_error("A track is selected more than once.");
    tracks.push_back({path, MusicFileStamp(file)});
  };
  for (const auto& path : paths) {
    check();
    struct stat file;
    if (path.empty() || path.front() != '/' || lstat(path.c_str(), &file))
      throw std::runtime_error("A selected path is no longer available.");
    if (!S_ISDIR(file.st_mode) || paths.size() != 1) {
      add(path, file);
      continue;
    }
    std::unique_ptr<DIR, int(*)(DIR*)> folder(opendir(path.c_str()), closedir);
    if (!folder) throw std::runtime_error("Cannot read the album folder.");
    for (;;) {
      check();
      errno = 0;
      const auto* entry = readdir(folder.get());
      if (!entry) {
        if (errno) throw std::runtime_error("Could not finish reading the album folder.");
        break;
      }
      if (!IsMusicFilename(entry->d_name)) continue;
      const auto child = path + (path.back() == '/' ? "" : "/") + entry->d_name;
      struct stat item;
      if (lstat(child.c_str(), &item)) throw std::runtime_error("The album folder changed. Select it again.");
      if (S_ISREG(item.st_mode)) add(child, item);
    }
    struct stat after;
    if (lstat(path.c_str(), &after) || MusicFileStamp(after) != MusicFileStamp(file))
      throw std::runtime_error("The album folder changed. Select it again.");
    std::sort(tracks.begin(), tracks.end(), [](const MusicSource& a, const MusicSource& b) {
      return a.path < b.path;
    });
  }
  if (tracks.empty()) throw std::runtime_error("No supported local music files in this folder.");
  return tracks;
}

namespace {
// Caller holds storeLock while inspecting the cache entry.
const MusicChoice *CurrentChoice(const std::string &path, const struct stat &file)
{
  try { Load(); } catch (const std::exception&) { return nullptr; }
  const auto entry = cache.find(path);
  if (entry != cache.end() && entry->second.source.stamp == MusicFileStamp(file))
    return &entry->second;
  return nullptr;
}
}

MusicTags RecognizedMusicTags(const std::string& path, const struct stat& file)
{
  std::lock_guard<std::mutex> guard(storeLock);
  const auto* choice = CurrentChoice(path, file);
  return choice ? choice->tags : MusicTags{};
}

MusicEditionSelection RecognizedMusicEdition(const std::string& path, const struct stat& file)
{
  std::lock_guard<std::mutex> guard(storeLock);
  const auto* choice = CurrentChoice(path, file);
  return choice ? choice->edition : MusicEditionSelection{};
}

bool MusicSourcesUseRelease(const std::vector<MusicSource>& sources, const std::string& release)
{
  if (release.empty() || sources.empty()) return false;
  std::lock_guard<std::mutex> guard(storeLock);
  Load();
  for (const auto& source : sources) {
    const auto found = cache.find(source.path);
    if (found == cache.end() || found->second.source.stamp != source.stamp ||
        found->second.edition.releaseId != release) return false;
  }
  return true;
}

void SaveRecognizedMusic(const std::vector<MusicChoice>& choices)
{
  if (choices.empty()) throw std::runtime_error("No music choices to apply.");
  std::lock_guard<std::mutex> guard(storeLock);
  Load();
  Choices updated(cache);
  for (const auto& choice : choices) {
    const auto& path = choice.source.path;
    struct stat file;
    if (lstat(path.c_str(), &file) || !S_ISREG(file.st_mode) || MusicFileStamp(file) != choice.source.stamp)
      throw std::runtime_error("A track changed during recognition. Nothing was applied.");
    updated[path] = choice;
  }
  Persist(updated);
}

void ApplyRecognizedMusicAttributes(const MusicChoice &expected,
                                    const std::function<struct stat()> &write) {
  std::lock_guard<std::mutex> guard(storeLock);
  Load();
  auto entry = cache.find(expected.source.path);
  if (entry == cache.end() || entry->second.source.stamp != expected.source.stamp)
    throw std::runtime_error("This accepted music choice is no longer current.");
  const auto &tags = entry->second.tags;
  if (tags.artist != expected.tags.artist || tags.title != expected.tags.title ||
      tags.album != expected.tags.album || tags.track != expected.tags.track)
    throw std::runtime_error("The accepted music choice changed. Reopen the preview.");

  const auto updatedStamp = MusicFileStamp(write());
  struct stat current;
  if (lstat(expected.source.path.c_str(), &current) ||
      updatedStamp != MusicFileStamp(current))
    throw std::runtime_error("File changed after writing; the private choice was not updated.");

  if (updatedStamp != expected.source.stamp) {
    Choices updated(cache);
    updated.at(expected.source.path).source.stamp = updatedStamp;
    Persist(updated);
  }
}
}
