// SPDX-License-Identifier: MIT
#include "WorkingSelection.h"
#include "PaneNavigationState.h"
#include "StoredFields.h"
#include "VirtualFile.h"
#include "UnavailableVolume.h"
#include <fs_info.h>
#include <optional>
#include <sys/stat.h>

namespace Listi {
namespace {
std::optional<SavedMark> CurrentMark(const std::string &path, int64_t device, int64_t inode) {
  if (IsVirtual(path)) return SavedMark{};
  struct stat st;
  fs_info volume;
  if (device < 0 || inode < 0 || path.empty() || path.front() != '/' ||
      InterruptedVolumes().ContainsDevice(device) ||
      lstat(path.c_str(), &st) || st.st_dev != device || st.st_ino != inode ||
      fs_stat_dev(st.st_dev, &volume) || !volume.device_name[0])
    return std::nullopt;
  return SavedMark{volume.device_name, inode, st.st_crtim.tv_sec, int32_t(st.st_crtim.tv_nsec)};
}

bool MatchesWorkingMark(const WorkingMarks &marks, const std::string &path, int64_t device, int64_t inode) {
  const auto found = marks.find(path);
  if (found == marks.end() || found->second.inode != inode) return false;
  const auto now = CurrentMark(path, device, inode);
  const auto &saved = found->second;
  return now && now->inode == saved.inode && now->volume == saved.volume &&
         now->seconds == saved.seconds && now->nanos == saved.nanos;
}

}

void RestoreWorkingMarks(PaneModel &entries, const PaneNavigationState &state) {
  if (state.workingMarks.empty() || entries.archiveVersion != state.archiveVersion) return;
  std::vector<std::string> selected;
  for (const auto *row : entries.Visible())
    if (!row->parent && MatchesWorkingMark(state.workingMarks, row->path, row->device, row->node))
      selected.push_back(row->path);
  entries.SetSelection(selected, "");
}

void WriteWorkingMarks(BMessage &tab, const PaneNavigationState &state) {
  // Suspended tabs reopened from disk may not have listed their rows yet.
  auto marks = state.workingMarks;
  for (const auto &[path, identity] : state.selection) {
    if (auto current = CurrentMark(path, identity.first, identity.second))
      marks[path] = std::move(*current);
  }
  if (!marks.empty() && !state.archiveVersion.empty())
    CheckStoredField(tab.AddString("selectionArchive", state.archiveVersion.c_str()));
  for (const auto &[path, mark] : marks) {
    BMessage entry;
    CheckStoredField(entry.AddString("path", path.c_str()));
    if (mark.inode >= 0) {
      CheckStoredField(entry.AddString("volume", mark.volume.c_str()));
      CheckStoredField(entry.AddInt64("inode", mark.inode));
      CheckStoredField(entry.AddInt64("birth", mark.seconds));
      CheckStoredField(entry.AddInt32("nanos", mark.nanos));
    }
    CheckStoredField(tab.AddMessage("selected", &entry));
  }
}

void ReadWorkingMarks(const BMessage &tab, PaneNavigationState &state) {
  state.archiveVersion = tab.GetString("selectionArchive", "");
  const auto count = StoredCount(tab, "selected");
  for (int32 i = 0; i < count; ++i) {
    const auto entry = StoredItem(tab, "selected", i);
    const std::string path = entry.GetString("path", "");
    SavedMark mark;
    if (path.empty()) throw std::runtime_error("Missing selected path in working set.");
    if (!IsVirtual(path)) {
      const char *volume;
      int64 inode, birth;
      int32 nanos;
      if (entry.FindString("volume", &volume) != B_OK || !*volume ||
          entry.FindInt64("inode", &inode) != B_OK || inode < 0 ||
          entry.FindInt64("birth", &birth) != B_OK ||
          entry.FindInt32("nanos", &nanos) != B_OK || nanos < 0 || nanos >= 1000000000)
        throw std::runtime_error("Invalid selected file identity in working set.");
      mark = {volume, inode, birth, nanos};
    }
    if (!state.workingMarks.emplace(path, std::move(mark)).second)
      throw std::runtime_error("Duplicate selected path in working set.");
  }
}
}
