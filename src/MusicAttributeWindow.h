// SPDX-License-Identifier: MIT
#pragma once

#include <Messenger.h>
#include <string>

class BWindow;

namespace Listi {
// Reads the current private choice and BFS fields; confirmation is separate.
void OpenMusicAttributeWindow(BWindow& parent, BMessenger pane, const std::string& path);
}
