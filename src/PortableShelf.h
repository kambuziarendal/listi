// SPDX-License-Identifier: MIT
#pragma once
#include "Shelf.h"

namespace Listi {
// The parent of the collection file is the project root for both operations.
void ExportPortableShelf(const std::string &file, const ShelfSnapshot &snapshot);
void ImportPortableShelf(const std::string &file, Shelf &working, size_t expectedRevision);
}
