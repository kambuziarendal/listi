// SPDX-License-Identifier: MIT
#pragma once
#include <Point.h>
#include "PaneModel.h"
#include <SupportDefs.h>
struct ContextAction {
  uint32 what = 0;
  bool folder = false;
  int value = 0;
  bool ascending = true, mouseChoice = false;
};
struct ContextMenuOptions {
  bool folder = false, history = false;
  size_t selected = 0;
  bool directory = false, local = false, dual = false, folderLocal = false;
  bool convertText = false;
  bool archiveAdd = false, archiveRemove = false, folderArchive = false;
  bool restoreSidebar = false, addShortcut = false;
  bool rememberView = false, addToShelf = false, singlePane = false;
  bool playbackSelection = false;
  bool musicSelection = false, musicColumnsAvailable = false, musicColumnsShown = false;
  std::string fileType;
  bool canSetBoardStatus = false;
  int boardLane = -1;
  bool groupByType = false;
  PaneSort sort;
  int view = 0;
  uint32 diskAction = 0;
};
ContextAction ShowContextMenu(BPoint screen, const ContextMenuOptions &options);
