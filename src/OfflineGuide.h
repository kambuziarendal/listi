// SPDX-License-Identifier: MIT
#pragma once

#include <SupportDefs.h>

class BMenu;

namespace Listi {
inline constexpr uint32 kOpenOfflineGuide = 'ogde';

BMenu *MakeOfflineGuideMenu();
void OpenOfflineGuide(const char *leaf = "index.md");
}
