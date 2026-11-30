// SPDX-License-Identifier: MIT
#pragma once
#include <Message.h>
#include <string>
namespace Listi {
BMessage LoadArchiveSettings(const std::string &path);
bool ArchiveFormatFavorite(const BMessage &settings, const std::string &format);
void SaveArchiveSettings(const std::string &path, const BMessage &baseline,
                         const BMessage &draft);
}
