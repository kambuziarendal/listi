// SPDX-License-Identifier: MIT
#pragma once
#include <Messenger.h>

namespace Listi {
constexpr uint32 kQuickName = 'qnme';
const char *QuickNameLabel();
void OpenQuickName(BMessenger owner, BMessenger &window, int32 pane,
                   const char *currentFolder);
}
