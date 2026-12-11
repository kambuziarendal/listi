// SPDX-License-Identifier: MIT
#pragma once

#include "Common.h"
#include "TerminalPanel.h"
#include <Catalog.h>
#include <iterator>

struct WorkspaceAction {
  const char *label;
  const char *description;
  uint32 message;
  const char *shortcut;
};

// The table keeps English text; show it through ActionText().
#define ACTION_TEXT(text) B_TRANSLATE_MARK_CONTEXT(text, "WorkspaceActions")
inline const char *ActionText(const char *text) {
  return B_TRANSLATE_NOCOLLECT_CONTEXT(text, "WorkspaceActions");
}

// Array indices are stored in named layouts. Append new commands, never reorder.
inline constexpr WorkspaceAction kWorkspaceActions[] = {
    {ACTION_TEXT("View"), ACTION_TEXT("View"), kView, "Shift+V"},
    {ACTION_TEXT("Edit"), ACTION_TEXT("Edit"), kEdit, "E"},
    {ACTION_TEXT("Copy"), ACTION_TEXT("Copy to other panel"), kCopy, "Shift+C"},
    {ACTION_TEXT("Move"), ACTION_TEXT("Move to other panel"), kMove, "M"},
    {ACTION_TEXT("Rename"), ACTION_TEXT("Rename"), kRename, "R"},
    {ACTION_TEXT("Trash"), ACTION_TEXT("Move to Trash"), kDelete, "D"},
    {ACTION_TEXT("All"), ACTION_TEXT("Select all"), kAll, "A"},
    {ACTION_TEXT("None"), ACTION_TEXT("Deselect all"), kNone, "Shift+A"},
    {ACTION_TEXT("Invert"), ACTION_TEXT("Invert selection"), kInvert, "I"},
    {ACTION_TEXT("New folder"), ACTION_TEXT("New folder"), kMkdir, "N"},
    {ACTION_TEXT("Terminal"), ACTION_TEXT("Terminal here"), kTerminal, "T"},
    {ACTION_TEXT("Operations"), ACTION_TEXT("Operations"), kShowJobs, "O"},
    {ACTION_TEXT("CLI window"), ACTION_TEXT("CLI in its own window"), Listi::kShowFloatingTerminal,
     "Shift+T"},
    {ACTION_TEXT("Copy to window…"), ACTION_TEXT("Copy to window…"), kCopyToWindow, ""}};
inline const std::vector<int32> kCompactWorkspaceActions = {0, 2, 3, 4, 9};
static_assert(std::size(kWorkspaceActions) == WorkspaceLayout::ActionButtonCount);
