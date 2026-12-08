// SPDX-License-Identifier: MIT
#pragma once

#include <Messenger.h>
#include <string>
#include <vector>

namespace Listi {
// Opens a local setup/preview window. Only the Look up action contacts services.
void OpenMusicRecognitionWindow(BMessenger owner, std::vector<std::string> paths);
}
