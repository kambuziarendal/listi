// SPDX-License-Identifier: MIT
#include "AlbumEdition.h"
#include "PluginLoader.h"
#include "MusicHelperPath.h"
#include "MusicLookupProcess.h"
#include "MusicRecognitionStore.h"
#include <Json.h>
#include <JsonMessageWriter.h>
#include <OS.h>
#include <algorithm>
#include <cmath>
#include <mutex>
#include <set>
#include <stdexcept>

namespace Listi {
namespace {
void WaitForMusicBrainz(const std::atomic<bool> &cancel) {
  // All album windows in this application share the service rate limit.
  static std::mutex lock;
  static bigtime_t next = 0;
  while (!cancel.load()) {
    bigtime_t delay;
    {
      std::lock_guard<std::mutex> guard(lock);
      const bigtime_t now = system_time();
      delay = next - now;
      if (delay <= 0) {
        next = now + 1050000;
        return;
      }
    }
    snooze(std::min<bigtime_t>(delay, 50000));
  }
  throw std::runtime_error("Release lookup cancelled.");
}

[[noreturn]] void InvalidReply() {
  throw std::runtime_error("Invalid response for the selected release.");
}

int Number(const BMessage &item, const char *field) {
  const double value = item.GetDouble(field, 0);
  if (!(value >= 1 && value <= 2048 && value == std::floor(value))) InvalidReply();
  return static_cast<int>(value);
}

uint8_t Nibble(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return 10 + c - 'a';
  InvalidReply();
}
}

AlbumEditionReply LookupAlbumEdition(const std::string &releaseId, bool fetchCover,
                                     const std::atomic<bool> &cancel) {
  if (!MediaPlugin()) throw std::runtime_error("Install listi_media to look up album editions.");
  const auto id = CanonicalMusicBrainzId(releaseId);
  if (id.empty()) throw std::runtime_error("Select a MusicBrainz release first.");
  WaitForMusicBrainz(cancel);
  const auto request = "{\"release_id\":\"" + id + "\",\"cover\":" + (fetchCover ? "true}" : "false}");
  const auto response = RunMusicLookup("/boot/system/bin/python3", MusicHelperPath("listi-album-edition.py"),
                                       request, cancel);
  BMessage root, array;
  AlbumEditionReply result;
  if (!response.successful || BJson::Parse(response.json.data(), response.json.size(), root) != B_OK ||
      root.what != B_JSON_MESSAGE_WHAT_OBJECT || id != root.GetString("release_id", "") ||
      root.FindBool("complete", &result.complete) != B_OK ||
      root.FindMessage("tracks", &array) != B_OK || array.what != B_JSON_MESSAGE_WHAT_ARRAY)
    InvalidReply();
  result.releaseId = id;
  result.listStatus = root.GetString("list_status", "");
  result.coverStatus = root.GetString("cover_status", "");
  const int32 count = array.CountNames(B_ANY_TYPE);
  if (count > 2048 || result.complete != (count > 0)) InvalidReply();
  std::set<std::string> ids;
  int disc = 0, position = 0;
  for (int32 i = 0; i < count; ++i) {
    BMessage row;
    if (array.FindMessage(std::to_string(i).c_str(), &row) != B_OK ||
        row.what != B_JSON_MESSAGE_WHAT_OBJECT) InvalidReply();
    EditionTrack track{CanonicalMusicBrainzId(row.GetString("id", "")), row.GetString("title", ""),
                       Number(row, "disc"), Number(row, "position")};
    if (track.id.empty() || !ids.insert(track.id).second || track.title.empty()) InvalidReply();
    if (track.disc == disc + 1) {
      disc = track.disc;
      position = 0;
    }
    if (disc == 0 || track.disc != disc || track.position != ++position) InvalidReply();
    result.tracks.push_back(std::move(track));
  }

  const std::string hex = root.GetString("cover_hex", "");
  if ((!fetchCover && !hex.empty()) || hex.size() > 2 * 1024 * 1024 || hex.size() % 2)
    InvalidReply();
  result.cover.reserve(hex.size() / 2);
  for (size_t i = 0; i < hex.size(); i += 2)
    result.cover.push_back((Nibble(hex[i]) << 4) | Nibble(hex[i + 1]));
  return result;
}
}
