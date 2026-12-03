// SPDX-License-Identifier: MIT
#pragma once
#include <SupportDefs.h>
#include <string>
#include <vector>

namespace Listi {
constexpr uint32 kMatchRecordings = 'mrcp';
void OpenRecordingMatchWindow(std::vector<std::string> paths);
}
