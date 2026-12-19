// SPDX-License-Identifier: MIT
#pragma once
#include "MediaOrganizer.h"
#include <SupportDefs.h>
#include <string>

class BWindow;
namespace Listi {
inline constexpr uint32 kInspectMediaFolder = 'mfin', kDismissMediaFolderHint = 'mfhd';
// A browser implementing this menu command receives the inspected path (string),
// saved type ("Movies" or "Series"), and pinned device/node (int64 each).
inline constexpr uint32 kOpenMediaOrganizer = kOrganizeMedia;
void OpenMediaFolderKindWindow(BWindow *owner, const std::string &path,
                               int64 device, int64 node, int side);
}
