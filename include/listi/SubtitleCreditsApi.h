// SPDX-License-Identifier: MIT
#pragma once
#include "PluginApi.h"

#define LISTI_SUBTITLE_CREDITS_SYMBOL "listi_subtitle_credits_v1"
struct ListiSubtitleCreditsV1 {
  uint32_t magic;
  uint32_t apiVersion;
  const char *id;
  ListiResult (*preview)(const char *, size_t, void *, ListiNetBytes);
};
