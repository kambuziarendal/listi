#include <Screen.h>
// SPDX-License-Identifier: MIT
#include "AdaptiveScrollView.h"
#include "ColumnRows.h"
#include "PropertiesWindow.h"
#include "FileProperties.h"
#include "FolderSize.h"
#include "ViewVisibility.h"
#include <StringForSize.h>
#include <Font.h>
#include "PathList.h"
#include "ThemeTextView.h"
#include "Utf8Prefix.h"
#include <Button.h>
#include <Alert.h>
#include <Volume.h>
#include <Application.h>
#include <algorithm>
#include "AdaptiveColumnList.h"
#include <ColumnTypes.h>
#include <GroupView.h>
#include <LayoutBuilder.h>
#include <MenuField.h>
#include <MenuItem.h>
#include <PopUpMenu.h>
#include <ScrollView.h>
#include <StringView.h>
#include <TextControl.h>
#include <Window.h>
#include <thread>
#include <mutex>
#include <functional>
#include <sstream>
#include <iomanip>
#include <Catalog.h>

#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "PropertiesWindow"

namespace {
using namespace Listi;
constexpr uint32 kRefresh = 'prrf', kEdit = 'pred', kNew = 'prnw',
                 kSave = 'prsv', kRemove = 'prrm', kDiscard = 'prdc',
                 kPermissions = 'prpm', kFinished = 'prdn', kCanQuit = 'prcq';
constexpr uint32 kMeasureSize = 'prsz', kSizeFinished = 'prsf',
                 kEmptyChildren = 'prec', kSizeOmissions = 'prso', kSizeBreakdown = 'prsb', kAdvanced = 'prad';
std::mutex windowsMutex;
std::vector<BMessenger> propertyWindows;
class ByteCountColumn : public BSizeColumn {
public:
  ByteCountColumn() : BSizeColumn(B_TRANSLATE("Bytes"), 72, 50, 220) {}
  void DrawField(BField *field, BRect rect, BView *view) override {
    const auto size = static_cast<BSizeField *>(field)->Size();
    if (size >= 0)
      DrawString(std::to_string(size).c_str(), view, rect);
  }
};
struct AttributeRow : BRow {
  FileAttribute value;
  explicit AttributeRow(const FileAttribute &a) : BRow(23), value(a) {
    SetField(new BStringField(a.name.c_str()), 0);
    SetField(new BStringField(AttributeTypeName(a.type).c_str()), 1);
    SetField(new BSizeField(a.size), 2);
    std::string preview = a.text;
    for (char &c : preview)
      if (c == '\n' || c == '\r' || c == '\t')
        c = ' ';
    if (preview.size() > 200)
      preview = preview.substr(0, Utf8PrefixBytes(preview, 200)) + "...";
    SetField(new BStringField(preview.c_str()), 3);
  }
};
constexpr uint32 kMakeSearchable = 'mkix', kComment = 'prcm';
constexpr const char *kCommentAttribute = "Media:Comment";
struct Delivery {
  std::string completion;
  std::mutex mutex;
  std::unique_ptr<PropertySnapshot> snapshot;
  std::shared_ptr<PropertySession> session;
  std::string error;
  bool changed = false;
};
struct SizeDelivery {
  std::atomic_bool cancelled{false};
  std::mutex mutex;
  FolderSizeResult result;
};
class PropertiesWindow : public BWindow {
  std::shared_ptr<PropertySession> session;
  std::shared_ptr<Delivery> delivery = std::make_shared<Delivery>();
  BMessenger pane;
  std::string path;
  PropertySnapshot snapshot;
  std::unique_ptr<FileAttribute> editing;
  BColumnListView *attributes;
  ThemeTextView *details, *value;
  BStringView *location, *status, *heading;
  BTextControl *name, *permissions;
  BPopUpMenu *types;
  BMenuField *typeField;
  BButton *save, *remove, *discard, *edit, *create, *refresh, *apply;
  BButton *showColumn, *index, *comment;
  BGroupView *sizeGroup, *editor;
  BStringView *folderName, *created, *modified;
  BButton *advanced;
  bool expanded = false;
  BButton *measureSize, *showOmissions, *showBreakdown;
  BButton *showEmpty;
  ThemeTextView *emptyFolders;
  BView *emptyScroll;
  ThemeTextView *breakdown;
  BView *breakdownScroll;
  ThemeTextView *omittedPaths;
  BView *omissionScroll;
  BStringView *sizeTotal, *sizeCounts, *sizeExclusions;
  std::shared_ptr<SizeDelivery> sizeScan;
  bool discardSizeScan = false;
  bool busy = false, creating = false, confirmRemove = false;
  bool stale = false, retainPermissions = false, editingComment = false;
  std::string originalName, originalValue, cleanPermissions;
  type_code originalType = B_STRING_TYPE;
  mode_t permissionBase = 0;
  type_code Type() const {
    if (editing)
      return editing->type;
    auto item = types->FindMarked();
    return item ? item->Message()->GetInt32("type", B_STRING_TYPE)
                : B_STRING_TYPE;
  }
  bool Dirty() const {
    return (editing || creating) &&
           (originalName != name->Text() || originalValue != value->Text() ||
            originalType != Type());
  }
  std::string PermissionText() const {
    std::ostringstream current;
    current << std::oct << std::setfill('0') << std::setw(3) << permissionBase;
    return current.str();
  }
  bool PermissionDirty() const {
    return session && cleanPermissions != permissions->Text();
  }
  void Status(const std::string &s) {
    status->SetText(s.c_str());
    status->SetToolTip(s.c_str());
  }
  static BStringView *Line(const char *name, const char *text) {
    auto line = new BStringView(name, text);
    line->SetExplicitMinSize(BSize(0, B_SIZE_UNSET));
    line->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));
    line->SetTruncation(B_TRUNCATE_MIDDLE);
    return line;
  }
  void SizeStatus(const std::string &total, const std::string &exclusions = {},
                  const std::string &omissions = {},
                  const std::string &children = {}, const std::string &empty = {}) {
    sizeCounts->SetText("");
    SetViewVisible(sizeCounts, false);
    SetViewVisible(sizeExclusions, !exclusions.empty());
    sizeTotal->SetText(total.c_str());
    sizeTotal->SetToolTip(total.c_str());
    sizeExclusions->SetText(exclusions.c_str());
    sizeExclusions->SetToolTip(exclusions.empty() ? nullptr : exclusions.c_str());
    ResetSizeDetails(*omittedPaths, *omissionScroll, *showOmissions,
                     omissions, B_TRANSLATE("Show omissions"));
    SetViewVisible(showOmissions, !omissions.empty());
    ResetSizeDetails(*emptyFolders, *emptyScroll, *showEmpty, empty, B_TRANSLATE("Empty subfolders"));
    SetViewVisible(showEmpty, !empty.empty());
    ResetSizeDetails(*breakdown, *breakdownScroll, *showBreakdown,
                     children, B_TRANSLATE("Show breakdown"));
  }
  static void ResetSizeDetails(ThemeTextView &view, BView &scroll, BButton &button,
                               const std::string &text, const char *label) {
    view.SetText(text.c_str());
    view.ScrollTo(0, 0);
    if (!scroll.IsHidden(&scroll))
      scroll.Hide();
    button.SetLabel(label);
    button.SetEnabled(!text.empty());
  }
  static void ToggleSizeDetails(BView &scroll, BButton &button,
                                const char *show, const char *hide) {
    if (!button.IsEnabled())
      return;
    if (scroll.IsHidden(&scroll)) {
      scroll.Show();
      button.SetLabel(hide);
    } else {
      scroll.Hide();
      button.SetLabel(show);
    }
  }
  void ClearSizeScan() {
    if (sizeScan) {
      discardSizeScan = true;
      sizeScan->cancelled.store(true);
    }
    SizeStatus(B_TRANSLATE("Contents: not counted"));
  }
  void SizeControls() {
    const bool folder = S_ISDIR(snapshot.stat.st_mode);
    if (folder && sizeGroup->IsHidden(sizeGroup))
      sizeGroup->Show();
    else if (!folder && !sizeGroup->IsHidden(sizeGroup))
      sizeGroup->Hide();
    SetViewVisible(folderName, folder);
    SetViewVisible(created, folder);
    SetViewVisible(modified, folder);
    SetViewVisible(advanced, folder);
    SetViewVisible(editor, session && (!folder || expanded));
    advanced->SetLabel(expanded ? B_TRANSLATE("Hide advanced details") : B_TRANSLATE("Advanced details…"));
    measureSize->SetLabel(sizeScan ? B_TRANSLATE("Cancel scan") : B_TRANSLATE("Calculate folder size"));
    measureSize->SetEnabled(sizeScan ? !sizeScan->cancelled.load()
                                     : folder && !busy && !stale);
  }
  void MeasureSize() {
    if (sizeScan) {
      sizeScan->cancelled.store(true);
      SizeStatus(B_TRANSLATE("Cancelling folder-size scan..."));
      SizeControls();
      return;
    }
    if (busy || stale || !S_ISDIR(snapshot.stat.st_mode))
      return;
    auto holder = std::make_shared<SizeDelivery>();
    BMessenger target(this);
    try {
      std::thread([holder, target, originalPath = path, expected = snapshot.stat] {
        FolderSizeResult result;
        try {
          result = MeasureFolderSize(originalPath, expected, holder->cancelled);
        } catch (const std::exception &error) {
          result.errors = 1;
          result.omissions.push_back({originalPath, error.what()});
        }
        {
          std::lock_guard<std::mutex> lock(holder->mutex);
          holder->result = std::move(result);
        }
        target.SendMessage(kSizeFinished);
      }).detach();
      sizeScan = std::move(holder);
      SizeStatus(B_TRANSLATE("Scanning folder..."));
    } catch (const std::system_error &error) {
      SizeStatus(B_TRANSLATE("Could not start the folder-size scan."), error.what());
    }
    SizeControls();
  }
  void SizeFinished() {
    if (!sizeScan)
      return;
    auto holder = std::move(sizeScan);
    if (discardSizeScan) {
      discardSizeScan = false;
      SizeControls();
      return;
    }
    std::lock_guard<std::mutex> lock(holder->mutex);
    const auto &result = holder->result;
    std::ostringstream total, exclusions, omissions, children;
    char readable[64];
    if (!result.Partial() && result.entries.empty())
      total << B_TRANSLATE("Empty folder");
    else
      total << (result.Partial() ? B_TRANSLATE("Partial: ") : B_TRANSLATE("Contents: "))
            << string_for_size(result.bytes, readable, sizeof(readable));
    if (result.cancelled)
      total << B_TRANSLATE(" (cancelled)");
    std::ostringstream counts;
    counts << result.files << (result.files == 1 ? B_TRANSLATE(" file") : B_TRANSLATE(" files"))
           << " · " << result.folders << (result.folders == 1 ? B_TRANSLATE(" subfolder") : B_TRANSLATE(" subfolders"));
    if (result.duplicateLinks || result.symlinks || result.special ||
        result.otherVolumes || result.errors)
      exclusions << B_TRANSLATE("Some entries were not counted.");
    children << B_TRANSLATE("Exact file content: ") << result.bytes << B_TRANSLATE(" bytes\n");
    if (!exclusions.str().empty())
      children << B_TRANSLATE("Skipped: ") << result.duplicateLinks << B_TRANSLATE(" duplicate hard links, ")
               << result.symlinks << B_TRANSLATE(" symbolic links, ") << result.special
               << B_TRANSLATE(" special entries, ") << result.otherVolumes << B_TRANSLATE(" other-volume entries, ")
               << result.errors << B_TRANSLATE(" errors detected\n");
    if (result.omissionsLimited)
      omissions << B_TRANSLATE("Only the first ") << result.omissions.size()
                << B_TRANSLATE(" distinct omissions are listed.\n");
    for (const auto &omission : result.omissions)
      omissions << DisplayPathBytes(omission.path) << ": " << omission.reason << '\n';
    if (!result.entries.empty() || !result.Partial()) {
      children << (result.Partial() ? B_TRANSLATE("Partial: ") : "")
               << B_TRANSLATE("Logical bytes by modification age at scan start\n");
      for (const auto &band : result.ages.bands) {
        // Round the share to ten steps; keep a nonzero contribution visible.
        const int steps = band.bytes
            ? std::max(1, int(10.0L * band.bytes / result.bytes + 0.5L)) : 0;
        children << band.label << ": " << band.files
                 << (band.files == 1 ? B_TRANSLATE(" file, ") : B_TRANSLATE(" files, ")) << band.bytes << " B  ["
                 << std::string(steps, '#') << std::string(10 - steps, '.') << "]\n";
      }
    }
    if (!result.Partial() && !result.rootChanged) {
      children << B_TRANSLATE("\nImmediate regular files last modified at least 365 days ago:\n");
      bool foundOld = false;
      for (const auto &entry : result.entries) {
        if (entry.oldRegularFile) {
          children << DisplayPathBytes(entry.name) << '\n';
          foundOld = true;
        }
      }
      if (!foundOld)
        children << B_TRANSLATE("None at scan time.\n");
    }
    if (!result.entries.empty()) {
      children << "\n";
      const auto ranked = result.RankedFolders();
      if (!ranked.empty()) {
        children << B_TRANSLATE("Observed folders by logical total (shared files count once per folder):\n");
        for (size_t index : ranked) {
          const auto &entry = result.entries[index];
          children << (entry.Partial() ? B_TRANSLATE("Unknown") : std::to_string(entry.subtreeBytes) + " B")
                   << "  " << DisplayPathBytes(entry.name) << "/\n";
        }
        children << "\n";
      }
      children << B_TRANSLATE("Largest first. Shared file bytes go to the first entry by name.\n");
      if (result.rootChanged)
        children << B_TRANSLATE("The folder or its path changed. Entries reflect the scan, not the current folder.\n");
      for (const auto &entry : result.entries) {
        children << entry.bytes << " B  " << DisplayPathBytes(entry.name)
                 << (entry.directory ? "/" : "");
        if (entry.Partial())
          children << B_TRANSLATE("  [partial]");
        if (entry.cancelled)
          children << B_TRANSLATE(" [cancelled]");
        if (entry.otherVolumes)
          children << " [" << entry.otherVolumes << B_TRANSLATE(" other-volume omitted]");
        if (entry.errors)
          children << " [" << entry.errors << B_TRANSLATE(" errors]");
        if (entry.duplicateLinks)
          children << " [" << entry.duplicateLinks << B_TRANSLATE(" duplicate hard links skipped]");
        if (entry.symlinks)
          children << " [" << entry.symlinks << B_TRANSLATE(" symbolic links skipped]");
        if (entry.special)
          children << " [" << entry.special << B_TRANSLATE(" special entries skipped]");
        children << '\n';
      }
    }
    std::string empty;
    if (!result.Partial() && !result.rootChanged) {
      for (const auto &entry : result.entries) {
        if (entry.ObservedEmptyDirectory())
          empty += DisplayPathBytes(entry.name) + "\n";
      }
      if (empty.empty())
        empty = B_TRANSLATE("No immediate subfolders were empty at scan time.");
    }
    SizeStatus(total.str(), exclusions.str(), omissions.str(),
               result.entries.empty() && result.Partial() ? "" : children.str(), empty);
    sizeCounts->SetText(counts.str().c_str());
    SetViewVisible(sizeCounts, true);
    sizeTotal->SetToolTip((std::to_string(result.bytes) + B_TRANSLATE(" logical bytes counted")).c_str());
    SizeControls();
  }
  void Controls() {
    SizeControls();
    const bool ready = !busy && !stale;
    bool writable = (editing && editing->editable) || creating;
    name->SetEnabled(ready && creating && !editingComment);
    value->MakeEditable(ready && writable);
    typeField->SetEnabled(ready && creating && !editingComment);
    save->SetEnabled(ready && writable);
    remove->SetEnabled(ready && editing && editing->editable);
    discard->SetEnabled(!busy && (!stale || PermissionDirty()));
    edit->SetEnabled(ready);
    comment->SetEnabled(ready && snapshot.supportsFileComment);
    save->SetLabel(editingComment ? B_TRANSLATE("Save comment") : B_TRANSLATE("Save attribute"));
    showColumn->SetEnabled(ready && pane.IsValid());
    index->SetEnabled(ready && session);
    create->SetEnabled(ready && snapshot.writableKind);
    refresh->SetEnabled(!busy);
    permissions->SetEnabled(ready && snapshot.writableKind &&
                            !(snapshot.stat.st_mode & 07000));
    apply->SetEnabled(permissions->IsEnabled());
    remove->SetLabel(confirmRemove ? B_TRANSLATE("Confirm remove") : B_TRANSLATE("Remove attribute"));
  }
  void Reset(bool keepPermissionDraft = false) {
    editing.reset();
    editingComment = false;
    creating = false;
    confirmRemove = false;
    originalName = "";
    originalValue = "";
    originalType = B_STRING_TYPE;
    name->SetText("");
    value->SetText("");
    types->ItemAt(0)->SetMarked(true);
    heading->SetText(B_TRANSLATE("Choose an attribute and Edit, or create a new one."));
    if (!keepPermissionDraft) {
      permissionBase = snapshot.stat.st_mode & 07777;
      cleanPermissions = stale ? "" : PermissionText();
      permissions->SetText(cleanPermissions.c_str());
    }
    Controls();
  }
  bool MayReplaceDraft() {
    if (stale) {
      Status(B_TRANSLATE("Properties are out of date. Refresh before editing."));
      return false;
    }
    if (Dirty() || PermissionDirty()) {
      Status(
          B_TRANSLATE("Save or Discard your draft before loading another value or refreshing."));
      return false;
    }
    return true;
  }
  void Work(std::function<void(PropertySession &)> change = {},
            bool keepPermissionDraft = false) {
    if (busy || (stale && change))
      return;
    delivery->completion.clear();
    delivery->changed = false;
    retainPermissions = keepPermissionDraft;
    busy = true;
    Controls();
    Status(change ? B_TRANSLATE("Saving metadata...") : B_TRANSLATE("Reading properties..."));
    auto holder = delivery;
    auto current = session;
    auto target = BMessenger(this);
    auto originalPath = path;
    std::thread([holder, current, target, originalPath, change]() mutable {
      BMessage done(kFinished);
      bool changed = false;
      try {
        if (!current)
          current = std::make_shared<PropertySession>(originalPath);
        if (change) {
          change(*current);
          changed = true;
        }
        auto result = std::make_unique<PropertySnapshot>(current->Read());
        std::lock_guard<std::mutex> lock(holder->mutex);
        holder->snapshot = std::move(result);
        holder->session = current;
        holder->error.clear();
      } catch (const std::exception &e) {
        std::lock_guard<std::mutex> lock(holder->mutex);
        holder->snapshot.reset();
        holder->changed = changed;
        holder->error = e.what();
      }
      target.SendMessage(&done);
    }).detach();
  }
  void Colors() {
    attributes->SetColor(B_COLOR_BACKGROUND,
                         ui_color(B_DOCUMENT_BACKGROUND_COLOR));
    attributes->SetColor(B_COLOR_TEXT, ui_color(B_DOCUMENT_TEXT_COLOR));
    attributes->SetColor(B_COLOR_SELECTION,
                         ui_color(B_CONTROL_HIGHLIGHT_COLOR));
    attributes->SetColor(B_COLOR_SELECTION_TEXT,
                         ui_color(B_CONTROL_TEXT_COLOR));
    attributes->SetColor(B_COLOR_NON_FOCUS_SELECTION,
                         tint_color(ui_color(B_PANEL_BACKGROUND_COLOR), .8f));
    attributes->Invalidate();
  }

public:
  PropertiesWindow(const std::string &p, BMessenger owner)
      : BWindow(BRect(100, 90, 850, 710), B_TRANSLATE("Listi: Properties"), B_TITLED_WINDOW,
                B_AUTO_UPDATE_SIZE_LIMITS),
        pane(owner), path(p) {
    const auto leaf = path.substr(path.find_last_of('/') + 1);
    folderName = Line("folder name", leaf.empty() ? path.c_str() : leaf.c_str());
    folderName->SetFont(be_bold_font);
    created = Line("folder created", "");
    modified = Line("folder modified", "");
    advanced = new BButton(B_TRANSLATE("Advanced details…"), new BMessage(kAdvanced));
    editor = new BGroupView(B_VERTICAL, 6);
    location = Line("property path", p.c_str());
    location->SetToolTip(p.c_str());
    details = new ThemeTextView("property details", B_PANEL_BACKGROUND_COLOR,
                                B_PANEL_TEXT_COLOR);
    details->MakeEditable(false);
    details->MakeSelectable(true);
    details->SetExplicitMinSize(BSize(0, 62));
    details->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, 72));
    sizeGroup = new BGroupView(B_VERTICAL, 2);
    sizeGroup->SetExplicitMinSize(BSize(std::min(460.0f, BScreen(this).Frame().Width() - 40), B_SIZE_UNSET));
    measureSize = new BButton(B_TRANSLATE("Calculate folder size"), new BMessage(kMeasureSize));
    sizeTotal = Line("folder size total", B_TRANSLATE("Contents: not counted"));
    sizeCounts = Line("folder size counts", "");
    sizeExclusions = Line("folder size exclusions", "");
    showBreakdown = new BButton(B_TRANSLATE("Show breakdown"), new BMessage(kSizeBreakdown));
    showBreakdown->SetEnabled(false);
    breakdown = new ThemeTextView("folder size breakdown",
                                   B_DOCUMENT_BACKGROUND_COLOR, B_DOCUMENT_TEXT_COLOR);
    breakdown->MakeEditable(false);
    breakdown->MakeSelectable(true);
    breakdown->SetWordWrap(true);
    breakdownScroll =
        new Listi::AdaptiveScrollView("folder size breakdown list", breakdown, false);
    breakdownScroll->SetExplicitMinSize(BSize(0, 76));
    breakdownScroll->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, 132));
    showEmpty = new BButton(B_TRANSLATE("Empty subfolders"), new BMessage(kEmptyChildren));
    emptyFolders = new ThemeTextView("empty immediate subfolders",
                                    B_DOCUMENT_BACKGROUND_COLOR, B_DOCUMENT_TEXT_COLOR);
    emptyFolders->MakeEditable(false);
    emptyFolders->MakeSelectable(true);
    emptyScroll = new Listi::AdaptiveScrollView("empty subfolder list", emptyFolders, false);
    emptyScroll->SetExplicitMinSize(BSize(0, 70));
    emptyScroll->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, 96));
    showOmissions = new BButton(B_TRANSLATE("Show omissions"), new BMessage(kSizeOmissions));
    showOmissions->SetEnabled(false);
    omittedPaths = new ThemeTextView("folder size omissions",
                                     B_DOCUMENT_BACKGROUND_COLOR, B_DOCUMENT_TEXT_COLOR);
    omittedPaths->MakeEditable(false);
    omittedPaths->MakeSelectable(true);
    omittedPaths->SetWordWrap(true);
    omissionScroll =
        new Listi::AdaptiveScrollView("folder size omission list", omittedPaths, false);
    omissionScroll->SetExplicitMinSize(BSize(0, 70));
    omissionScroll->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, 96));
    BLayoutBuilder::Group<>(sizeGroup)
        .Add(sizeTotal)
        .Add(sizeCounts)
        .AddGroup(B_HORIZONTAL, 8)
        .Add(measureSize)
        .Add(showBreakdown)
        .End()
        .AddGroup(B_HORIZONTAL, 8)
        .Add(sizeExclusions)
        .Add(showOmissions)
        .End()
        .Add(showEmpty)
        .Add(emptyScroll)
        .Add(breakdownScroll)
        .Add(omissionScroll);
    SetViewVisible(showEmpty, false);
    SetViewVisible(emptyScroll, false);
    permissions = new BTextControl("property permissions",
                                   B_TRANSLATE("Permissions (octal):"), "", nullptr);
    apply = new BButton(B_TRANSLATE("Apply permissions"), new BMessage(kPermissions));
    refresh = new BButton(B_TRANSLATE("Refresh"), new BMessage(kRefresh));
    attributes = new Listi::AdaptiveColumnList("property attributes",
                                     B_WILL_DRAW | B_NAVIGABLE, B_FANCY_BORDER);
    attributes->AddColumn(
        new BStringColumn(B_TRANSLATE("Attribute"), 215, 80, 800, B_TRUNCATE_MIDDLE), 0);
    attributes->AddColumn(
        new BStringColumn(B_TRANSLATE("Type"), 85, 60, 300, B_TRUNCATE_END), 1);
    attributes->AddColumn(new ByteCountColumn(), 2);
    attributes->AddColumn(
        new BStringColumn(B_TRANSLATE("Value / preview"), 345, 80, 1500, B_TRUNCATE_END), 3);
    attributes->SetSelectionMode(B_SINGLE_SELECTION_LIST);
    attributes->SetInvocationMessage(new BMessage(kEdit));
    attributes->SetTarget(this);
    attributes->SetExplicitMinSize(BSize(300, 100));
    comment = new BButton(B_TRANSLATE("File comment…"), new BMessage(kComment));
    comment->SetToolTip(B_TRANSLATE("Read or edit the Media:Comment text on a regular BFS file."));
    edit = new BButton(B_TRANSLATE("Edit selected"), new BMessage(kEdit));
    showColumn =
        new BButton(B_TRANSLATE("Show in Details"), new BMessage(kShowAttributeColumn));
    index = new BButton(B_TRANSLATE("Make searchable…"), new BMessage(kMakeSearchable));
    create = new BButton(B_TRANSLATE("New attribute"), new BMessage(kNew));
    heading = Line("property editing",
                   B_TRANSLATE("Choose an attribute and Edit, or create a new one."));
    name = new BTextControl("attribute name", B_TRANSLATE("Name:"), "", nullptr);
    name->TextView()->SetMaxBytes(254);
    types = new BPopUpMenu("attribute types");
    types->SetRadioMode(true);
    for (type_code type : EditableAttributeTypes) {
      auto message = new BMessage('prty');
      message->AddInt32("type", type);
      types->AddItem(new BMenuItem(AttributeTypeName(type).c_str(), message));
    }
    types->ItemAt(0)->SetMarked(true);
    typeField = new BMenuField(B_TRANSLATE("Type:"), types);
    value = new ThemeTextView("attribute value", B_DOCUMENT_BACKGROUND_COLOR,
                              B_DOCUMENT_TEXT_COLOR);
    value->SetMaxBytes(4096);
    value->SetWordWrap(true);
    auto scroll = new Listi::AdaptiveScrollView("attribute editor", value, false);
    scroll->SetExplicitMinSize(BSize(0, 70));
    scroll->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, 100));
    save = new BButton(B_TRANSLATE("Save attribute"), new BMessage(kSave));
    remove = new BButton(B_TRANSLATE("Remove attribute"), new BMessage(kRemove));
    discard = new BButton(B_TRANSLATE("Discard draft"), new BMessage(kDiscard));
    status = Line("property status", B_TRANSLATE("Reading properties..."));
    auto close = new BButton(B_TRANSLATE("Close"), new BMessage(B_QUIT_REQUESTED));
    BLayoutBuilder::Group<>(editor)
        .Add(details)
        .AddGroup(B_HORIZONTAL, 8)
        .Add(permissions)
        .Add(apply)
        .End()
        .Add(attributes)
        .AddGroup(B_HORIZONTAL, 8)
        .Add(comment)
        .Add(edit)
        .Add(create)
        .Add(showColumn)
        .Add(index)
        .AddGlue()
        .End()
        .Add(heading)
        .AddGroup(B_HORIZONTAL, 8)
        .Add(name)
        .Add(typeField)
        .End()
        .Add(scroll)
        .AddGroup(B_HORIZONTAL, 8)
        .Add(save)
        .Add(remove)
        .Add(discard)
        .AddGlue()
        .End();
    BLayoutBuilder::Group<>(this, B_VERTICAL, 6)
        .SetInsets(10)
        .Add(folderName)
        .Add(sizeGroup)
        .Add(location)
        .Add(created)
        .Add(modified)
        .Add(advanced)
        .Add(editor)
        .AddGlue()
        .Add(status)
        .AddGroup(B_HORIZONTAL, 8)
        .Add(refresh)
        .AddGlue()
        .Add(close)
        .End();
    omissionScroll->Hide();
    breakdownScroll->Hide();
    AddShortcut('W', B_COMMAND_KEY, new BMessage(B_QUIT_REQUESTED));
    AddShortcut(B_ESCAPE, B_NO_COMMAND_KEY, new BMessage(B_QUIT_REQUESTED));
    {
      std::lock_guard<std::mutex> lock(windowsMutex);
      propertyWindows.emplace_back(this);
    }
    Reset();
    Colors();
    Show();
    PostMessage(kRefresh);
  }
  ~PropertiesWindow() override {
    if (sizeScan)
      sizeScan->cancelled.store(true);
    std::lock_guard<std::mutex> lock(windowsMutex);
    propertyWindows.erase(std::remove(propertyWindows.begin(),
                                      propertyWindows.end(), BMessenger(this)),
                          propertyWindows.end());
  }
  bool QuitRequested() override {
    if (busy) {
      Status(B_TRANSLATE("Metadata work is still running. Please wait before closing."));
      return false;
    }
    if (Dirty() || PermissionDirty()) {
      Status(B_TRANSLATE("Unsaved changes: Save or Discard before closing."));
      return false;
    }
    return true;
  }
  void MessageReceived(BMessage *message) override {
    switch (message->what) {
    case kAdvanced:
      if (expanded && (Dirty() || PermissionDirty())) {
        Status(B_TRANSLATE("Save or Discard the draft before hiding advanced details."));
        break;
      }
      expanded = !expanded;
      SizeControls();
      break;
    case kEmptyChildren:
      ToggleSizeDetails(*emptyScroll, *showEmpty, B_TRANSLATE("Empty subfolders"), B_TRANSLATE("Hide empty subfolders"));
      break;
    case kMeasureSize:
      MeasureSize();
      break;
    case kSizeFinished:
      SizeFinished();
      break;
    case kSizeOmissions:
      ToggleSizeDetails(*omissionScroll, *showOmissions,
                        B_TRANSLATE("Show omissions"), B_TRANSLATE("Hide omissions"));
      break;
    case kSizeBreakdown:
      ToggleSizeDetails(*breakdownScroll, *showBreakdown,
                        B_TRANSLATE("Show breakdown"), B_TRANSLATE("Hide breakdown"));
      break;
    case kCanQuit: {
      bool allowed = QuitRequested();
      if (!allowed)
        Activate();
      BMessage reply(B_REPLY);
      reply.AddBool("allow", allowed);
      message->SendReply(&reply);
      break;
    }
    case kFinished: {
      busy = false;
      std::lock_guard<std::mutex> lock(delivery->mutex);
      if (!delivery->error.empty()) {
        if (delivery->changed) {
          ClearSizeScan();
          stale = true;
          Listi::ClearColumnRows(*attributes);
          details->SetText(B_TRANSLATE("Properties are out of date. Refresh to read the saved metadata."));
          // A successful attribute save consumes that draft, not a separate
          // mode edit. Keep its original expected mode for the next Apply.
          Reset(retainPermissions);
        }
        Status((stale ? std::string(B_TRANSLATE("Metadata saved, but refresh failed: ")) : std::string()) +
               delivery->error);
        Controls();
        break;
      }
      stale = false;
      snapshot = std::move(*delivery->snapshot);
      delivery->snapshot.reset();
      session = delivery->session;
      if (S_ISDIR(snapshot.stat.st_mode)) {
        location->SetText((B_TRANSLATE("Location: ") + path).c_str());
        created->SetText((B_TRANSLATE("Created: ") + LocalFileDate(snapshot.stat.st_crtime)).c_str());
        modified->SetText((B_TRANSLATE("Modified: ") + LocalFileDate(snapshot.stat.st_mtime)).c_str());
        created->SetToolTip(created->Text());
        modified->SetToolTip(modified->Text());
      }
      details->SetText(snapshot.summary.c_str());
      auto *selection = static_cast<AttributeRow *>(attributes->CurrentSelection());
      const std::string selectedName = selection ? selection->value.name : "";
      Listi::ClearColumnRows(*attributes);
      for (const auto &a : snapshot.attributes) {
        auto *row = new AttributeRow(a);
        attributes->AddRow(row);
        if (a.name == selectedName)
          attributes->SetFocusRow(row, true);
      }
      Reset(retainPermissions);
      Status(
          retainPermissions ? B_TRANSLATE("Attribute saved. Apply or Discard the permission draft.")
          : !delivery->completion.empty() ? delivery->completion
          : snapshot.limited
              ? B_TRANSLATE("Attribute limit reached. Some entries are not shown.")
              : S_ISDIR(snapshot.stat.st_mode) && !expanded ? ""
              : B_TRANSLATE("Properties loaded. Changes require explicit Save or Apply."));
      break;
    }
    case kRefresh:
      if (!busy && (stale || MayReplaceDraft())) {
        ClearSizeScan();
        Work({}, stale && PermissionDirty());
      }
      break;
    case kDiscard:
      if (!busy) {
        Reset();
        Status(stale ? B_TRANSLATE("Draft cleared. Saved changes remain on disk. Refresh to reload.")
                     : B_TRANSLATE("Draft cleared. No changes were written by Discard."));
      }
      break;
    case kNew:
      if (!busy && MayReplaceDraft()) {
        Reset();
        creating = true;
        heading->SetText(
            B_TRANSLATE("Creating a new attribute. Existing names will not be replaced."));
        Controls();
        name->MakeFocus();
      }
      break;
    case kShowAttributeColumn:
    case kMakeSearchable: {
      if (busy || (message->what == kMakeSearchable && !MayReplaceDraft()))
        break;
      auto row = static_cast<AttributeRow *>(attributes->CurrentSelection());
      if (!row) {
        Status(B_TRANSLATE("Select an attribute first."));
        break;
      }
      auto attr = row->value;
      if (message->what == kShowAttributeColumn) {
        BMessage add(kShowAttributeColumn), reply;
        add.AddString("attribute", attr.name.c_str());
        if (pane.SendMessage(&add, &reply, 500000, 1000000) != B_OK)
          Status(B_TRANSLATE("The original pane is unavailable."));
        else
          Status(reply.GetString("status", B_TRANSLATE("Column added to Details.")));
        break;
      }
      if (!IndexableAttribute(attr.type)) {
        Status(B_TRANSLATE("This attribute type cannot be indexed by BFS."));
        break;
      }
      char volume[B_FILE_NAME_LENGTH] = {};
      if (BVolume(snapshot.stat.st_dev).GetName(volume) != B_OK) {
        Status(B_TRANSLATE("Cannot identify the affected volume."));
        break;
      }
      std::string warning = B_TRANSLATE("Create or check the ") +
                            AttributeTypeName(attr.type) + B_TRANSLATE(" index for “") +
                            attr.name + B_TRANSLATE("” on the entire volume “") + volume +
                            B_TRANSLATE("”? Existing files will not be rewritten.");
      auto alert = new BAlert("Volume index", warning.c_str(), B_TRANSLATE("Cancel"),
                              B_TRANSLATE("Make searchable"));
      alert->SetDefaultButton(alert->ButtonAt(0));
      alert->SetShortcut(0, B_ESCAPE);
      if (alert->Go() != 1)
        break;
      auto holder = delivery;
      Work([holder, attr](PropertySession &s) {
        auto result = s.MakeSearchable(attr);
        std::lock_guard<std::mutex> lock(holder->mutex);
        holder->completion = result;
      });
      break;
    }
    case kComment:
    case kEdit: {
      if (busy || !MayReplaceDraft())
        break;
      const bool fileComment = message->what == kComment;
      const FileAttribute *attribute = nullptr;
      if (fileComment) {
        if (!snapshot.supportsFileComment)
          break;
        for (const auto &a : snapshot.attributes)
          if (a.name == kCommentAttribute)
            attribute = &a;
        if (!attribute && snapshot.limited) {
          Status(B_TRANSLATE("Attribute list incomplete. Cannot confirm whether a comment exists."));
          break;
        }
      } else {
        auto row = static_cast<AttributeRow *>(attributes->CurrentSelection());
        if (!row) {
          Status(B_TRANSLATE("Select an attribute first."));
          break;
        }
        attribute = &row->value;
      }
      editing = attribute ? std::make_unique<FileAttribute>(*attribute) : nullptr;
      if (fileComment && editing && editing->type != B_STRING_TYPE)
        editing->editable = false;
      editingComment = fileComment;
      creating = !editing;
      confirmRemove = false;
      originalName = editing ? editing->name : kCommentAttribute;
      originalValue = editing ? editing->text : "";
      originalType = editing ? editing->type : B_STRING_TYPE;
      name->SetText(originalName.c_str());
      value->SetText(originalValue.c_str());
      for (int32 i = 0; i < types->CountItems(); ++i)
        types->ItemAt(i)->SetMarked(
            uint32(types->ItemAt(i)->Message()->GetInt32("type", 0)) ==
            originalType);
      if (types->Superitem())
        types->Superitem()->SetLabel(AttributeTypeName(originalType).c_str());
      const bool writable = creating || editing->editable;
      const std::string title = fileComment ? B_TRANSLATE("File comment (Media:Comment)")
          : std::string(writable ? B_TRANSLATE("Editing: ") : B_TRANSLATE("Read-only: ")) + originalName;
      heading->SetText(title.c_str());
      heading->SetToolTip(heading->Text());
      Controls();
      if (!writable)
        Status(B_TRANSLATE("This system attribute, type or value is inspection-only."));
      else if (fileComment) {
        Status(B_TRANSLATE("Save comment writes only this text attribute. Discard leaves the file unchanged."));
        value->MakeFocus();
      } else
        Status(B_TRANSLATE("Save updates this attribute only. Switching file selection does not retarget it."));
      break;
    }
    case kSave: {
      if (busy || (!creating && (!editing || !editing->editable)))
        break;
      auto expected =
          editing ? std::make_shared<FileAttribute>(*editing) : nullptr;
      std::string key = name->Text(), text = value->Text();
      type_code type = Type();
      Work([expected, key, text, type](auto &s) {
        s.Save(expected.get(), key, type, text);
      }, PermissionDirty());
      break;
    }
    case kRemove: {
      if (busy || !editing || !editing->editable)
        break;
      if (Dirty() || PermissionDirty()) {
        Status(B_TRANSLATE("Save or Discard the draft before removing an attribute."));
        break;
      }
      if (!confirmRemove) {
        confirmRemove = true;
        Controls();
        Status(
            B_TRANSLATE("Remove this attribute, not the file? Click Confirm remove, or Discard to cancel."));
        break;
      }
      auto expected = *editing;
      Work([expected](auto &s) { s.Remove(expected); });
      break;
    }
    case kPermissions: {
      if (busy || !session)
        break;
      if (Dirty()) {
        Status(B_TRANSLATE("Save or Discard the attribute draft first."));
        break;
      }
      mode_t expected = permissionBase;
      std::string text = permissions->Text();
      Work([expected, text](auto &s) { s.Permissions(expected, text); });
      break;
    }
    case B_COLORS_UPDATED:
      BWindow::MessageReceived(message);
      Colors();
      break;
    default:
      BWindow::MessageReceived(message);
    }
  }
};
}
void OpenFileProperties(const std::string &path, BMessenger pane) {
  new PropertiesWindow(path, pane);
}

bool FilePropertiesAllowQuit() {
  std::vector<BMessenger> windows;
  {
    std::lock_guard<std::mutex> lock(windowsMutex);
    windows = propertyWindows;
  }
  for (auto &window : windows) {
    BMessage question(kCanQuit), reply;
    if (window.SendMessage(&question, &reply, 500000, 500000) != B_OK) {
      if (window.IsValid())
        return false;
    } else if (!reply.GetBool("allow", false))
      return false;
  }
  return true;
}
