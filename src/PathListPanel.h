// SPDX-License-Identifier: MIT
#pragma once
#include "PathList.h"
#include <Messenger.h>
class BView;
namespace Listi {
constexpr uint32 kImportPathList = 'ipls', kImportLineList = 'iplf', kImportFromFolder = 'ipfd';
BView *CreatePathListPanel(BMessenger owner, int32 pane, SearchHit list, std::string folder, PathListFormat format);
}
