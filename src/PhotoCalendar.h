// SPDX-License-Identifier: MIT
#pragma once
#include <string>
class BWindow;
namespace Listi {
void OpenPhotoCalendar(BWindow *owner, const std::string &folder, bool includeSubfolders);
}
