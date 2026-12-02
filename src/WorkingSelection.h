// SPDX-License-Identifier: MIT
#pragma once
#include <cstdint>
#include <map>
#include <string>
class BMessage;
class PaneModel;
namespace Listi {
struct SavedMark {
  // Local mount numbers can change after reboot. Use the backing device name,
  // inode and creation timestamp; virtual rows have only their provider path.
  std::string volume;
  int64_t inode = -1, seconds = 0;
  int32_t nanos = 0;
};
using WorkingMarks = std::map<std::string, SavedMark>;
struct PaneNavigationState;
void WriteWorkingMarks(BMessage &tab, const PaneNavigationState &state);
void ReadWorkingMarks(const BMessage &tab, PaneNavigationState &state);
void RestoreWorkingMarks(PaneModel &entries, const PaneNavigationState &state);
}
