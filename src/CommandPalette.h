// SPDX-License-Identifier: MIT
#pragma once
#include <Message.h>
#include <string>
#include <vector>

class BMenu;
class BWindow;
namespace Listi {
class SavedPlaces;
constexpr uint32 kCommandPalette = 'cmpa', kPaletteAction = 'cpac', kPaletteFolder = 'cpfd';
void OpenCommandPalette(BWindow &, BMenu &, const SavedPlaces &,
                        const std::vector<std::string> &recent, int side);
bool InvokePaletteAction(BMenu &, const BMessage &);
}
