// SPDX-License-Identifier: MIT
#include "../../include/listi/SubtitleCreditsApi.h"
#include "SubtitleCreditText.h"

#ifndef LISTI_PLUGIN_BUILD_API_VERSION
#define LISTI_PLUGIN_BUILD_API_VERSION LISTI_PLUGIN_API_VERSION
#endif

namespace {
ListiResult Preview(const char *bytes, size_t length, void *output, ListiNetBytes receive) {
  try {
    const auto text = Listi::SubtitleCreditText({bytes, length});
    return receive(output, text.data(), text.size()) ? kListiOk : kListiStopped;
  } catch (...) {
    return kListiFailed;
  }
}
}
extern "C" __attribute__((visibility("default"))) const ListiSubtitleCreditsV1
    listi_subtitle_credits_v1 = {
        LISTI_PLUGIN_MAGIC, LISTI_PLUGIN_BUILD_API_VERSION, "listi_net", Preview};
