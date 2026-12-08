// SPDX-License-Identifier: MIT
#pragma once
#include <optional>
#include "PathList.h"
#include <Messenger.h>
class BView;
namespace Listi {
constexpr uint32 kPastePathPanel = 'plcp', kImportPathList = 'ipls', kImportLineList = 'iplf', kImportFromFolder = 'ipfd';
BView *CreatePathListPanel(BMessenger owner, int32 pane, SearchHit list, std::string folder, PathListFormat format, std::optional<std::string> text = {}, bool fromStdin = false);
}
