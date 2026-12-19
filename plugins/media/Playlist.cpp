// SPDX-License-Identifier: MIT
#include "../../include/listi/BuildStamp.h"
LISTI_STAMP(listi_plugin_build_v1, "listi_media");

#include "PluginApi.h"
#include <cstring>

namespace ListiMedia {
int CoverPriority(const char *name);
int CompareEdition(const ListiEditionPositionV1 *, size_t, const ListiEditionPositionV1 *,
                   size_t, unsigned char *);
int PartBefore(const ListiPlaybackPartV1 *, const ListiPlaybackPartV1 *, int,
               int (*)(ListiMediaBytesV1, ListiMediaBytesV1));
size_t QueueStep(size_t, size_t, int, void *, int (*)(void *, size_t));
int VideoName(const char *, const char *, void *, int (*)(void *, const char *, const char *));
ListiResult MusicRequest(const ListiMediaBytesV1 *, size_t, ListiMediaBytesV1,
                         ListiMediaBytesV1, void *, int (*)(void *, const char *, size_t));
}

#ifndef LISTI_PLUGIN_BUILD_API_VERSION
#define LISTI_PLUGIN_BUILD_API_VERSION LISTI_PLUGIN_API_VERSION
#endif

namespace {
ListiResult Playlist(const char *const *paths, size_t count, void *context,
                     int (*emit)(void *, const char *, size_t)) {
  constexpr char header[] = "#EXTM3U\n";
  if (!emit(context, header, sizeof(header) - 1))
    return kListiStopped;
  for (size_t i = 0; i < count; ++i)
    if (!emit(context, paths[i], std::strlen(paths[i])) || !emit(context, "\n", 1))
      return kListiStopped;
  return kListiOk;
}
} // namespace

extern "C" __attribute__((visibility("default"))) const ListiMediaPluginV1 listi_media_plugin_v1 = {
    LISTI_PLUGIN_MAGIC, LISTI_PLUGIN_BUILD_API_VERSION, "listi_media", Playlist, ListiMedia::CoverPriority, ListiMedia::CompareEdition, ListiMedia::MusicRequest, ListiMedia::VideoName,
    ListiMedia::PartBefore, ListiMedia::QueueStep};
