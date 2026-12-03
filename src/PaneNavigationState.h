// SPDX-License-Identifier: MIT
#pragma once
#include "NavigationHistory.h"
#include "NameFilter.h"
#include "PaneModel.h"
#include "WorkingSelection.h"
#include "SavedSearches.h"
#include <Point.h>
#include <map>

namespace Listi {
// Value state only. Workers, messengers, row pointers and open files belong to
// the visible pane, never to a suspended tab or detached navigation snapshot.
struct PaneNavigationState {
  std::string location = "/boot/home", displayLabel, filter, focused;
  // Session identity only; device numbers do not survive a reboot.
  int64_t folderDevice = -1;
  NavigationHistory history;
  std::optional<VisitPosition> pendingVisit;
  std::map<std::string, SavedSearch> queries;
  std::map<std::string, std::pair<int64_t, int64_t>> selection;
  std::pair<int64_t, int64_t> focusIdentity{-1, -1};
  WorkingMarks workingMarks;
  PaneSort sorting;
  std::string sortAttribute; // Custom Details column slots are pane-local.
  int32 view = -1, folderView = -1;
  bool workingSetView = false;
  NameFilterMode filterMode = NameFilterMode::Literal;
  BPoint scroll{0, 0};
  std::string archiveVersion;
};
constexpr uint32 kOpenSearchList = 'osli';
}
