// SPDX-License-Identifier: MIT
#pragma once
#include "PluginApi.h"

namespace Listi {
inline ListiMediaTickAction FolderPlayerTick(int failed, int ended, int paused, int skip) {
  if (failed) return kListiMediaStop;
  if ((ended && !paused) || skip) return kListiMediaAdvance;
  return kListiMediaWait;
}
}
