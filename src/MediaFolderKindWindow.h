// SPDX-License-Identifier: MIT
#pragma once
#include <SupportDefs.h>
#include <string>

class BWindow;
namespace Listi {
inline constexpr uint32 kInspectMediaFolder = 'mfin';
void OpenMediaFolderKindWindow(BWindow *owner, const std::string &path,
                               int64 device, int64 node);
}
