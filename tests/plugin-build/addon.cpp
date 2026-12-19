// SPDX-License-Identifier: MIT
#include "PluginApi.h"
#include "BuildStamp.h"
#define EXPORT extern "C" __attribute__((visibility("default")))
#if MODE == 1
EXPORT const char listi_plugin_build_v1[] = "ListiBinary/" ROLE "/0.38.2-1/old";
#elif MODE == 2
EXPORT const char listi_plugin_build_v1[] = "ListiBinary/" ROLE "/" LISTI_BUILD_VERSION "/other";
#elif MODE == 3
LISTI_STAMP(listi_plugin_build_v1, ROLE);
#endif

// Supply real V1 layouts with every required pointer populated.
template<class R, class... Args> R Empty(Args...) { return {}; }
#define ID LISTI_PLUGIN_MAGIC, 1, ROLE
#if SLOT == 0
static const ListiArchiveWriterV1 writer{Empty, Empty, Empty};
EXPORT const ListiPluginV1 listi_plugin{ID, &writer};
#elif SLOT == 1
static const ListiDocumentReaderV1 reader{Empty};
EXPORT const ListiDocumentPluginV1 listi_plugin{ID, &reader};
EXPORT const ListiCalendarPluginV1 listi_calendar_plugin_v1{ID, Empty};
#elif SLOT == 2
EXPORT const ListiMediaPluginV1 listi_media_plugin_v1{ID, Empty, Empty, Empty, Empty, Empty, Empty, Empty};
#elif SLOT == 3
EXPORT const ListiToolsPluginV1 listi_tools_plugin_v1{
    ID, [](const char *) -> ListiTerminalFunction { return +[] {}; }, Empty, Empty, Empty};
#else
EXPORT const ListiNetPluginV1 listi_net_plugin_v1{ID, Empty, Empty, Empty, Empty, Empty};
#endif
