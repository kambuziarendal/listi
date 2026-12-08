// SPDX-License-Identifier: MIT
#pragma once
class BMessageFilter;
class Pane;
class BWindow;
namespace Listi {
bool CanPeekSelectedFolder(const Pane &pane);
void PeekSelectedFolder(BWindow &owner, const Pane &pane);
BMessageFilter *CreateFolderPeekFilter(const bool &commanderKeys);
}
