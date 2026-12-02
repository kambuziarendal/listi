// SPDX-License-Identifier: MIT
#include "AlbumEdition.h"
#include "MusicLookupProcess.h"
#include <Application.h>
#include <cassert>
#include <cstdio>
#include <stdexcept>

using namespace Listi;
static const std::string release = "10000000-0000-4000-a000-000000000001";
static const std::string track = "20000000-0000-4000-a000-000000000001";
static std::string reply, request;
static int calls;

extern "C" MusicLookupReply __wrap__ZN5Listi14RunMusicLookupERKSsS1_S1_RKSt6atomicIbE(
    const std::string &, const std::string &helper, const std::string &data, const std::atomic<bool> &) {
  assert(helper.find("listi-album-edition.py") != std::string::npos);
  ++calls;
  request = data;
  return {reply, true};
}

static std::string Result(const std::string &id, const std::string &tracks, bool complete,
                          const std::string &hex) {
  return "{\"release_id\":\"" + id + "\",\"complete\":" + (complete ? "true" : "false") +
         ",\"tracks\":[" + tracks + "],\"list_status\":\"checked\",\"cover_hex\":\"" + hex +
         "\",\"cover_status\":\"cover result\"}";
}

int main() {
  BApplication app("application/x-vnd.Listi-AlbumEditionTest");
  std::atomic<bool> cancel{false};
  const std::string row = "{\"id\":\"" + track + "\",\"title\":\"Æon\",\"disc\":1,\"position\":1}";
  reply = Result(release, row, true, "89ff");
  const auto good = LookupAlbumEdition(release, true, cancel);
  assert(request == "{\"release_id\":\"" + release + "\",\"cover\":true}");
  assert(good.releaseId == release && good.complete && good.tracks.size() == 1 &&
         good.tracks[0].id == track && good.tracks[0].position == 1 && good.tracks[0].disc == 1 &&
         good.tracks[0].title == "Æon" && good.cover == std::vector<uint8_t>({0x89, 0xff}));
  reply = Result(release, "", false, "");
  const auto incomplete = LookupAlbumEdition(release, false, cancel);
  assert(!incomplete.complete && incomplete.tracks.empty() && incomplete.cover.empty());
  assert(request.find("\"cover\":false") != std::string::npos);
  const auto refused = [&](const std::string &id) {
    try { LookupAlbumEdition(id, false, cancel); }
    catch (const std::runtime_error &) { return true; }
    return false;
  };
  reply = Result(track, row, true, "");
  assert(refused(release));  // Wrong edition even though title, list and structure look valid.
  reply = Result(release, row + "," + row, true, "");
  assert(refused(release));
  reply = Result(release, row, true, "ff");
  assert(refused(release));  // A list-only lookup must not introduce a downloaded cover.
  const int before = calls;
  assert(refused("not an MBID") && calls == before);
  cancel.store(true);
  assert(refused(release) && calls == before);
  puts("PASS exact release response, unknown list, unexpected art, duplicate rows, cancellation");
}
