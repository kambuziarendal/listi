// SPDX-License-Identifier: MIT
#pragma once
#include "BulkRename.h"
#include <functional>

namespace Listi {
std::string ReviewRenameReferences(const BulkRenamePreview &, const std::function<bool()> &proceed);
struct MoveReferenceSelection {
  std::string folder, path;
  NodeIdentity folderIdentity, fileIdentity;
};
std::string ReviewMoveReferences(const MoveReferenceSelection &, const std::function<bool()> &proceed);
void ShowMoveReferences(const MoveReferenceSelection &);
void ShowRenameReferences(const BulkRenamePreview &);
}
