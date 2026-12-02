// SPDX-License-Identifier: MIT
#pragma once
#include <SupportDefs.h>
#include <string>
#include <sys/types.h>

namespace Listi {
inline constexpr uint32 kDownloadSubtitles = 'sucd';
void OpenSubtitleDownloadWindow(const std::string& folder, dev_t parentDevice, ino_t parentNode,
                                const std::string& video, dev_t device, ino_t node);
}
