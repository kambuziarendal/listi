// SPDX-License-Identifier: MIT
#pragma once
#include <GroupView.h>
#include <string>
#include <vector>
struct PaneEntry;
namespace Listi {
inline constexpr unsigned kFolderPlay = 'fmpl';
BGroupView* CreateFolderPlayer();
void StopFolderPlayback(BGroupView* player);
void PlayFolder(BGroupView* player, const std::string& folder,
                const std::vector<PaneEntry*>& rows, const std::string& selected);
}
