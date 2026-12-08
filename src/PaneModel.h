// SPDX-License-Identifier: MIT
#pragma once
#include "FileOperation.h"
#include "PaneSort.h"
#include "ProjectTemplatePreview.h"
#include "DiskActions.h"
#include "FolderCompareInspection.h"
#include <cstdint>
#include <ctime>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>
class BBitmap;
namespace Listi { class QuickNameFilter; }
struct AttributeCellPreview {
  std::string text;
  uint32_t type = 0;
};
struct PaneEntry {
  std::string name, path;
  std::vector<AttributeCellPreview> attributeCells;
  bool directory = false, parent = false, sizeKnown = true;
  int kind = 0, transferState = 0;
  int64_t device = -1, node = -1;
  int64_t size = 0, modified = 0;
  int64_t nativeChanged = 0;
  int32_t nativeModifiedNanos = -1, nativeChangedNanos = -1;
  int32_t permissions = -1; // A virtual listing may omit its mode.
  bool modifiedKnown = false;
  // Older providers supply nonzero times without an explicit presence flag.
  bool HasModified() const { return modifiedKnown || modified != 0; }
  std::string modifiedFraction, providerIdentity;
  float fraction = 0;
  std::shared_ptr<BBitmap> icon;
  bool iconRequested = false;
  std::unique_ptr<Listi::DiskPartition> partition;
  bool unmountedDisk = false, partitionVolume = false, readOnlyVolume = false;
  const char *DisplaySuffix() const { return readOnlyVolume ? " (read-only)" : ""; }
};
std::string FileTypeKey(const std::string &name);

struct SelectionSummary {
  size_t visible = 0, selected = 0, files = 0, folders = 0, links = 0,
         unknown = 0;
  size_t dated = 0;
  std::tm oldestModified{}, newestModified{};
  std::string ModifiedDateRange() const;
  uint64_t bytes = 0;
  bool overflow = false;
};
// Pane owns entries and selection. Renderers never own each other's state.
// All access occurs on the window thread; scanner messages carry values only.
class PaneModel {
public:
  void Clear();
  bool searchRowsStale = false; // Keep selection for display, not as a file-operation input.
  std::string archiveVersion; // Set only on complete directory scan, never per member.
  std::string remoteFolderPath, remoteFolderId;
  void BindRemoteView(Listi::Job &, const std::string &destination) const;
  void BindArchiveView(Listi::Job &, const std::string &location) const;
  bool MatchesSnapshot(const std::vector<std::unique_ptr<PaneEntry>> &) const;
  void Add(std::unique_ptr<PaneEntry> entry);
  // Scans expose matching rows immediately, then sort once at completion.
  void AddScanned(std::unique_ptr<PaneEntry> entry, const char *query,
                  bool restoreSelection);
  void AddScanned(std::unique_ptr<PaneEntry> entry, const Listi::QuickNameFilter &filter,
                  bool restoreSelection);
  void Filter(const std::string &query);
  void Filter(const Listi::QuickNameFilter &filter);
  void Sort(PaneSort value);
  PaneSort Sorting() const { return sorting; }
  const std::vector<PaneEntry *> &Visible() const { return visible; }
  std::string PreviewProjectTemplate(const std::string &folder) const {
    return Listi::ProjectTemplatePreview(folder, entries);
  }
  size_t HiddenCount() const { return entries.size() - visible.size(); }
  bool IsSelected(const std::string &path) const {
    return selection.count(path);
  }
  std::vector<std::string> Selected() const;
  // Non-filesystem disk rows must never become file-operation sources.
  std::vector<std::string> SelectedFiles() const { return SelectedFiles(visible); }
  std::vector<std::string> SelectedFiles(const std::vector<PaneEntry *> &ordered) const;
  std::optional<Listi::SelectedInspectionPair> SelectedFilePair(const std::vector<PaneEntry *> &ordered) const;
  std::map<std::string, Listi::NodeIdentity> SelectedLocalIdentities(size_t limit = SIZE_MAX) const;
  std::map<std::string, Listi::FileEntry> SelectedRemoteEntries() const;
  const PaneEntry *OnlySelected() const;
  SelectionSummary Summary() const;
  void Select(int mode);
  std::string FocusedFileType() const;
  bool SelectSameFileType();
  bool SelectFilteredLocal(const Listi::QuickNameFilter &filter);
  size_t MatchPattern(const char *pattern, bool apply);
  void Pick(int index, bool extend, bool toggle);
  void RestoreSelection(const std::vector<std::string> &paths);
  void SetSelection(const std::vector<std::string> &paths,
                    const std::string &focus);
  PaneEntry *Focused() const;
  bool Transfer(const std::string &path, int state, float fraction);

private:
  PaneSort sorting;
  std::vector<std::unique_ptr<PaneEntry>> entries;
  std::vector<PaneEntry *> visible;
  std::set<std::string> selection;
  std::string focused, anchor;
};
