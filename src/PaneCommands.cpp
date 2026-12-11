// SPDX-License-Identifier: MIT
#include "Pane.h"
#include "QuickNameFilter.h"
#include "UnavailableVolume.h"
#include <Window.h>
#include <Entry.h>
#include <Roster.h>
#include "ArchiveEditor.h"
#include "ArchiveJobChecks.h"
#include "HexWindow.h"
#include "ImagePreview.h"
#include "InlineAction.h"
#include "MainWindow.h"
#include "MainWindowMenu.h"
#include "OpenWith.h"
#include "OperationQueue.h"
#include "PropertiesWindow.h"
#include "VirtualFile.h"
#include <Catalog.h>

#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "PaneCommands"

namespace {
constexpr uint32 kPreviewPattern = 'sppv';

bool IsLocalRegularRow(const PaneEntry &row) {
  // The local scanner marks special files as size-unknown and links as kind 2.
  return !row.parent && !row.unmountedDisk && !row.directory && row.kind == 0 &&
      row.sizeKnown && row.device >= 0 && row.node >= 0 &&
      !row.path.empty() && row.path.front() == '/';
}
}

void Pane::BindTransferDestination(Listi::Job &job) const {
  job.destination = Path();
  if (!job.destination.empty() && job.destination.front() == '/') {
    const auto [device, node] = FolderIdentity();
    if ((!LocationValid() && !IsScanning()) || device < 0 || node < 0 || IsSearchList())
      throw std::runtime_error("Wait for the destination folder to load, or reload it.");
    if (Listi::InterruptedVolumes().ContainsDevice(device))
      throw std::runtime_error(Listi::kUnavailableVolumeText);
    job.expectedDestination = {int32_t(device), node};
  } else {
    entries.BindArchiveView(job, job.destination);
    entries.BindRemoteView(job, job.destination);
  }
}

bool Pane::HasActiveLocalNameFilter() const {
  const auto &applied = CurrentNameFilter();
  return FilterModesAvailable() && !einn && SelectionRevision() >= 0 &&
      !directoryRefreshPending && !refreshPending && !mediaReadSuspended &&
      nameFilter.Error().empty() && applied.Active() &&
      applied.Query() == filter->Text() && applied.Mode() == FilterMode();
}

bool Pane::BindFilterSelection(BMessage &command) const {
  return HasActiveLocalNameFilter() &&
      command.AddInt32("pane", id) == B_OK &&
      command.AddInt64("revision", SelectionRevision()) == B_OK &&
      command.AddString("filter", filter->Text()) == B_OK &&
      command.AddInt32("filterMode", static_cast<int32>(FilterMode())) == B_OK;
}

const PaneEntry *Pane::SelectedFamilyImage() const {
  if (!FilterModesAvailable() || SelectionRevision() < 0 ||
      directoryRefreshPending || refreshPending || mediaReadSuspended)
    return nullptr;
  const auto *row = entries.OnlySelected();
  if (!row || !IsLocalRegularRow(*row)) return nullptr;
  const auto type = FileTypeKey(row->name);
  return type == ".dng" || type == ".jpeg" || type == ".jpg" ? row : nullptr;
}

bool Pane::CanSelectDngFamily() const {
  return SelectedFamilyImage() != nullptr;
}

void Pane::SelectDngFamily() {
  const auto *image = SelectedFamilyImage();
  if (!image) {
    SetStatus(B_TRANSLATE("Select one local DNG or JPEG file. Selection unchanged."));
    return;
  }

  const std::string_view stem = std::string_view(image->name).substr(0, image->name.rfind('.'));
  std::vector<std::string> paths{image->path};
  const bool fromJpeg = FileTypeKey(image->name) != ".dng";
  size_t rawCount = 0;
  for (const auto *row : entries.Visible()) {
    const std::string_view name = row->name;
    const size_t dot = name.rfind('.');
    if (dot != stem.size() || name.substr(0, dot) != stem || !IsLocalRegularRow(*row))
      continue;
    const auto type = FileTypeKey(row->name);
    if (row == image) continue;
    if (fromJpeg && type == ".dng") ++rawCount;
    if ((fromJpeg && type == ".dng") || type == ".jpg" || type == ".jpeg" || type == ".xmp")
      paths.push_back(row->path);
  }

  if (fromJpeg && rawCount != 1) {
    SetStatus(B_TRANSLATE("Expected exactly one visible same-stem DNG. Selection unchanged."));
    return;
  }
  if (paths.size() == 1) {
    SetStatus(B_TRANSLATE("No visible JPEG or XMP companions. Selection unchanged."));
    return;
  }
  entries.SetSelection(paths, image->path);
  SendSelection();
}

// Only committed selections belong here, not intermediate rubber-band frames.
void Pane::RememberSelection() {
  if (selectionHistory.folder != folderIdentity || !locationValid)
    selectionHistory = {};
  if (!locationValid || path[0] != '/' || folderIdentity.first < 0 || folderIdentity.second < 0)
    return;
  selectionHistory.folder = folderIdentity;
  std::map<std::string, SelectionHistory::Identity> now;
  if (lastSummary.selected) {
    for (const auto* row : entries.Visible()) {
      if (!row->parent && row->device >= 0 && row->node >= 0 && entries.IsSelected(row->path))
        now.emplace(row->path, SelectionHistory::Identity{row->device, row->node});
    }
  }
  if (now != selectionHistory.current) {
    // Some native selection changes clear the old rows before selecting new ones.
    if (!selectionHistory.current.empty())
      selectionHistory.previous = std::move(selectionHistory.current);
    selectionHistory.current = std::move(now);
  }
}

bool Pane::CanRestorePreviousSelection() const {
  return SelectionRevision() >= 0 && !mediaReadSuspended && path[0] == '/' &&
         selectionHistory.folder == folderIdentity && !selectionHistory.previous.empty();
}

void Pane::RestorePreviousSelection() {
  if (!CanRestorePreviousSelection() ||
      Listi::InterruptedVolumes().ContainsDevice(folderIdentity.first) ||
      Listi::InterruptedVolumes().Contains(path.String()) ||
      !Listi::SameSearchEntry({path.String(), folderIdentity.first, folderIdentity.second})) {
    SetStatus(B_TRANSLATE("Previous selection unavailable. Selection unchanged."));
    return;
  }
  std::vector<std::string> matches;
  for (const auto* row : entries.Visible()) {
    const auto old = selectionHistory.previous.find(row->path);
    if (!row->parent && old != selectionHistory.previous.end() &&
        old->second == SelectionHistory::Identity{row->device, row->node} &&
        !Listi::InterruptedVolumes().ContainsDevice(row->device) &&
        !Listi::InterruptedVolumes().Contains(row->path) &&
        Listi::SameSearchEntry({row->path, row->device, row->node}))
      matches.push_back(row->path);
  }
  if (matches.empty()) {
    SetStatus(B_TRANSLATE("No previous entries are still visible and unchanged. Selection unchanged."));
    return;
  }
  selectionHistory.previous.clear();
  entries.SetSelection(matches, matches.front());
  SendSelection();
}

bool Pane::HandleSelectionCommand(const BMessage &request, InlineAction &prompt,
                                  OperationQueue &queue) {
  switch (request.what) {
  case kRestorePreviousSelection:
    RestorePreviousSelection();
    return true;
  case kSelectFilter:
    if (!HasActiveLocalNameFilter() || request.GetInt32("pane", -1) != id ||
        request.GetInt64("revision", -1) != SelectionRevision() ||
        std::string_view(request.GetString("filter", "")) != filter->Text() ||
        request.GetInt32("filterMode", -1) != static_cast<int32>(FilterMode())) {
      SetStatus(B_TRANSLATE("The panel or filter changed. Selection unchanged."));
    } else if (!entries.SelectFilteredLocal(CurrentNameFilter())) {
      SetStatus(B_TRANSLATE("No selectable local matches. Filter and selection unchanged."));
    } else {
      filter->SetText("");
      ApplyFilter();
      FocusList();
    }
    return true;
  case kSelectPattern:
  case kPreviewPattern:
  case Listi::kApplyPattern:
    SelectByPattern(request, prompt, queue);
    return true;
  case kSelectType:
    if (!scanning && entries.SelectSameFileType())
      SendSelection();
    else
      PostMainWindowNotice(
          B_TRANSLATE(
          "Choose a file with a filename extension. Only visible files of that "
          "type are selected; folders and links are excluded."));
    return true;
  case kSelectDngFamily:
    SelectDngFamily();
    return true;
  case kAll:
  case kNone:
  case kInvert: {
    const int mode =
        request.what == kInvert ? 2 : (request.what == kAll ? 1 : 0);
    Select(mode);
    return true;
  }
  default:
    return false;
  }
}

void Pane::Select(int mode) {
  entries.Select(mode);
  SendSelection();
}

size_t Pane::MatchPattern(const char *pattern, bool apply) {
  const size_t count = entries.MatchPattern(pattern, apply);
  if (apply && count > 0)
    SendSelection();
  return count;
}

void Pane::SelectByPattern(const BMessage &request, InlineAction &prompt,
                           OperationQueue &queue) {
  const int64 revision = SelectionRevision();
  const char *busy = B_TRANSLATE("Finish or cancel the open question first.");
  if (request.what == kSelectPattern) {
    if (revision < 0) {
      SetStatus(B_TRANSLATE("Load a folder before selecting by pattern."));
      return;
    }
    BMessage preview(kPreviewPattern);
    preview.AddInt32("pane", id);
    preview.AddInt64("revision", revision);
    if (!prompt.Ask(
            B_TRANSLATE("Match visible names, including folders. Use * or ? (case-sensitive)."),
            B_TRANSLATE("Preview"), preview, "*"))
      queue.ErrorInfo(busy);
    return;
  }
  if (revision < 0 || request.GetInt32("pane", -1) != id ||
      request.GetInt64("revision", -1) != revision) {
    SetStatus(B_TRANSLATE("Panel contents changed. Start Select by pattern again."));
    return;
  }
  const char *pattern = request.GetString("name", "");
  const bool apply = request.what == Listi::kApplyPattern;
  const size_t count = MatchPattern(pattern, apply);
  if (count == 0) {
    SetStatus(B_TRANSLATE("0 matches. Selection unchanged."));
  } else if (!apply) {
    BMessage accepted(request);
    accepted.what = Listi::kApplyPattern;
    BString question(count == 1
        ? B_TRANSLATE("1 visible entry matches %pattern%. Replace the selection?")
        : B_TRANSLATE("%count% visible entries match %pattern%. Replace the selection?"));
    question.ReplaceFirst("%count%", std::to_string(count).c_str());
    question.ReplaceFirst("%pattern%", pattern);
    if (!prompt.Ask(question.String(), B_TRANSLATE("Select"), accepted))
      queue.ErrorInfo(busy);
  }
}

bool Pane::HandleOpenCommand(
    uint32 action, const BString &editor,
    const std::function<void(const std::string &)> &openPreview) {
  const char *missingSelection;
  switch (action) {
  case kFileTypeIcon:
    missingSelection = B_TRANSLATE("Select one local file or folder.");
    break;
  case kHexView:
    missingSelection = B_TRANSLATE("Select one local regular file for Hex view.");
    break;
  case kOpenWith:
    missingSelection = B_TRANSLATE("Select one local file for Open with.");
    break;
  case kProperties:
    missingSelection = B_TRANSLATE("Select one local file or folder for Properties.");
    break;
  case kPreviewOtherPanel:
  case kView:
  case kEdit:
  case kEditExternally:
  case kOpenSystem:
    missingSelection = B_TRANSLATE("Select exactly one file.");
    break;
  default:
    return false;
  }

  const auto path = SelectedPath();
  if (Listi::InterruptedVolumes().Contains(path)) {
    ShowStatus(Listi::kUnavailableVolumeText);
    return true;
  }
  if (path.empty()) {
    PostMainWindowNotice(missingSelection);
  } else if (action == kFileTypeIcon) {
    BEntry entry(path.c_str(), false);
    entry_ref ref;
    BMessage refs(B_REFS_RECEIVED);
    if (path.front() != '/' || Listi::IsVirtual(path) || !entry.Exists() ||
        entry.IsSymLink() || entry.GetRef(&ref) != B_OK) {
      PostMainWindowNotice(B_TRANSLATE("Choose a local file or folder, not a symbolic link."));
    } else {
      status_t status = refs.AddRef("refs", &ref);
      if (status == B_OK)
        status = be_roster->Launch("application/x-vnd.haiku-filetypes", &refs);
      if (status != B_OK && status != B_ALREADY_RUNNING)
        PostMainWindowNotice(B_TRANSLATE("Could not open Haiku FileTypes for this item."));
    }
  } else if (action == kHexView) {
    try {
      Inspector::OpenHexWindow(path);
    } catch (const std::exception &error) {
      PostMainWindowNotice(error.what());
    }
  } else if (action == kOpenWith) {
    OpenWithFile(path);
  } else if (action == kProperties) {
    OpenFileProperties(path, BMessenger(this));
  } else if (action == kPreviewOtherPanel) {
    openPreview({});
  } else if (action == kEdit && !Listi::IsVirtual(path)) {
    openPreview(path);
  } else if (action == kView) {
    ImagePreview::OpenWindow(path);
  } else {
    const bool externalEdit = action != kOpenSystem;
    if (externalEdit && Listi::ParseLocation(path).Archive()) {
      try {
        Listi::Job shown;
        entries.BindArchiveView(shown, path);
        Listi::ArchiveJobChecks::VerifyArchiveSets(shown);
        OpenArchiveEditor(path, editor.String(), shown);
      } catch (const std::exception &error) {
        PostMainWindowNotice(error.what());
      }
    } else {
      BMessage open(kOpenPaths);
      open.AddString("path", path.c_str());
      open.AddString("mode", externalEdit ? "edit" : "system");
      if (!externalEdit && !entries.archiveVersion.empty())
        open.AddString("archiveVersion", entries.archiveVersion.c_str());
      if (externalEdit)
        open.AddString("application", editor);
      Window()->PostMessage(&open);
    }
  }
  return true;
}
