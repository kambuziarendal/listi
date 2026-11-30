// SPDX-License-Identifier: MIT
#pragma once
#include "FileSearch.h"
#include <Messenger.h>
class BView;
namespace Listi {
constexpr uint32 kImportPathList = 'ipls', kImportFromFolder = 'ipfd';
BView *CreatePathListPanel(BMessenger owner, int32 pane, SearchHit list, std::string folder);
}
