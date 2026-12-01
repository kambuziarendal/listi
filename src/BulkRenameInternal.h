// SPDX-License-Identifier: MIT
#pragma once
#include "BulkRename.h"

namespace Listi::BulkRenameInternal {
bool SameNode(const struct stat &, const NodeIdentity &);
std::string Stamp(const struct stat &);
void RequireRegular(const struct stat &, const Job &);
void InspectFolder(const Job &);
void CheckTargets(BulkRenamePreview &);
} // namespace Listi::BulkRenameInternal
