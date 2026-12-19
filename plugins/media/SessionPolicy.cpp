// SPDX-License-Identifier: MIT
#include "MediaSessionPolicy.h"

#ifndef LISTI_PLUGIN_BUILD_API_VERSION
#define LISTI_PLUGIN_BUILD_API_VERSION LISTI_PLUGIN_API_VERSION
#endif

extern "C" __attribute__((visibility("default"))) const ListiMediaSessionPluginV1
listi_media_session_plugin_v1 = {
    LISTI_PLUGIN_MAGIC, LISTI_PLUGIN_BUILD_API_VERSION, "listi_media", Listi::FolderPlayerTick};
