// SPDX-License-Identifier: MIT
#include "PluginApi.h"
#include <string>
#include <unistd.h>

#ifndef LISTI_PLUGIN_BUILD_API_VERSION
#define LISTI_PLUGIN_BUILD_API_VERSION LISTI_PLUGIN_API_VERSION
#endif

namespace {
ListiResult Render(void *context, int (*run)(void *, const char *const *),
                   const char *source, const char *prefix, int page) {
  try {
    constexpr const char *tool = "/boot/system/bin/mutool";
    if (access(tool, X_OK) != 0)
      return kListiFailed;
    const auto output = std::string(prefix) + "%d.png";
    // N is MuPDF's last reflowed page; the host reads the emitted page numbers.
    const auto range = std::to_string(page) + ",N";
    const char *args[] = {tool, "draw", "-a", "-q", "-W", "480", "-H", "640",
                          "-S", "12", "-r", "108", "-w", "960", "-h", "1280",
                          "-F", "png", "-o", output.c_str(), source, range.c_str(), nullptr};
    return run(context, args) ? kListiOk : kListiStopped;
  } catch (...) {
    return kListiFailed;
  }
}
} // namespace

extern "C" __attribute__((visibility("default"))) const ListiDocumentRendererV1 listi_epub_plugin_v1 = {
    LISTI_PLUGIN_MAGIC, LISTI_PLUGIN_BUILD_API_VERSION, "listi_inspect", Render};
