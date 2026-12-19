// SPDX-License-Identifier: MIT
#include "PluginApi.h"
#include "DocumentRenderResult.h"

#ifndef LISTI_PLUGIN_BUILD_API_VERSION
#define LISTI_PLUGIN_BUILD_API_VERSION LISTI_PLUGIN_API_VERSION
#endif

extern "C" __attribute__((visibility("default"))) const ListiDocumentResultPluginV1
    listi_document_result_plugin_v1 = {
        LISTI_PLUGIN_MAGIC, LISTI_PLUGIN_BUILD_API_VERSION, "listi_inspect",
        [](int requested, const char *bytes, size_t size) -> int {
          if (!bytes) return 0;
          try { return Listi::DocumentRenderResult::PdfLastPage(requested, bytes, size); }
          catch (...) { return 0; }
        },
        [](const char *leaf, size_t size) -> int {
          return leaf ? Listi::DocumentRenderResult::EpubPage({leaf, size}) : 0;
        }};
