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
    constexpr const char *tool = "/boot/system/bin/pdftoppm";
    if (access(tool, X_OK) != 0)
      return kListiFailed;
    const auto pageNumber = std::to_string(page);
    const char *args[] = {tool, "-q", "-f", pageNumber.c_str(), "-l", pageNumber.c_str(),
                          "-singlefile", "-png", "-scale-to", "1600", source, prefix, nullptr};
    return run(context, args) ? kListiOk : kListiStopped;
  } catch (...) {
    return kListiFailed;
  }
}
} // namespace

extern "C" __attribute__((visibility("default"))) const ListiDocumentRendererV1 listi_pdf_plugin_v1 = {
    LISTI_PLUGIN_MAGIC, LISTI_PLUGIN_BUILD_API_VERSION, "listi_inspect", Render};
