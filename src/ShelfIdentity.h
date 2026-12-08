// SPDX-License-Identifier: MIT
#pragma once
#include "Shelf.h"
#include <sys/stat.h>

namespace Listi {
// Stable across BFS mount IDs on the same backing device. Empty without proof.
std::string BfsVolumeIdentity(dev_t device);
std::optional<ShelfProof> CaptureShelfProof(const std::string &path,
                                            const struct stat &entry);
ShelfState CheckShelfProof(const ShelfProof &, const struct stat &entry);
void ResolveShelfReferences(std::vector<ShelfEntry> &);
}
