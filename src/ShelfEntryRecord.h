// SPDX-License-Identifier: MIT
#pragma once
#include "Shelf.h"
#include <Message.h>

namespace Listi {
BMessage EncodeShelfEntry(const ShelfEntry &);
ShelfEntry DecodeShelfEntry(const BMessage &);
bool SameSavedShelfEntry(const ShelfEntry &, const ShelfEntry &);
}
