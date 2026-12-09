// SPDX-License-Identifier: MIT
#include "Common.h"
#include "MainWindowMenu.h"
#include "ScrollableForm.h"
#include "WrappedLabel.h"
#include "WorkspaceEditor.h"
#include <Alert.h>
#include <Button.h>
#include <CardLayout.h>
#include <CardView.h>
#include <CheckBox.h>
#include <GroupView.h>
#include <LayoutBuilder.h>
#include <MenuField.h>
#include <MenuItem.h>
#include <PopUpMenu.h>
#include <ScrollBar.h>
#include <ScrollView.h>
#include <StringView.h>
#include <StorageDefs.h>
#include <TextControl.h>
#include <Window.h>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <iterator>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <Catalog.h>

#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "Preferences"

rgb_color Preferences::Color(const BString &text) const {
  unsigned int r, g, b;
  if (text.Length() == 7 &&
      sscanf(text.String(), "#%2x%2x%2x", &r, &g, &b) == 3)
    return {(uint8)r, (uint8)g, (uint8)b, 255};
  return ui_color(B_PANEL_TEXT_COLOR);
}
std::string Preferences::MediaHintKey(const std::string &path, int64 node) {
  return std::to_string(node) + ":" + path;
}
bool Preferences::MediaHintDismissed(const std::string &path, int64 node) const {
  return dismissedMediaHints.count(MediaHintKey(path, node)) != 0;
}
void FolderView::LoadDetails(const BMessage &message) {
  groupByType = message.GetBool("groupByType", false);
  columns.reset();
  if (message.GetBool("hasColumns", false)) {
    columns.emplace();
    const char *name;
    for (int32 i = 0; i < 4 && message.FindString("column", i, &name) == B_OK; ++i) {
      if (*name && strlen(name) < B_ATTR_NAME_LENGTH &&
          std::find(columns->begin(), columns->end(), name) == columns->end())
        columns->emplace_back(name);
    }
  }
  PaneSort order{message.GetInt32("sort", -1), message.GetBool("ascending", true)};
  sortAttribute = message.GetString("sortAttribute", "");
  if (!sortAttribute.empty() && sortAttribute.size() < B_ATTR_NAME_LENGTH)
    sorting = PaneSort{3, order.ascending};
  else {
    sorting = order.StandardColumn() ? std::optional(order) : std::nullopt;
    sortAttribute.clear();
  }
}
void FolderView::StoreDetails(BMessage &message) const {
  if (groupByType) message.AddBool("groupByType", true);
  if (columns) {
    message.AddBool("hasColumns", true);
    for (const auto &name : *columns) message.AddString("column", name.c_str());
  }
  if (!sorting) return;
  if (sortAttribute.empty())
    message.AddInt32("sort", sorting->column);
  else
    message.AddString("sortAttribute", sortAttribute.c_str());
  message.AddBool("ascending", sorting->ascending);
}

static uint8 ReadRenameBinding(const BMessage &m, uint8 fallback) {
  int32 value = m.GetInt32("renameBinding", fallback);
  return value >= 0 && value < int32(std::size(Preferences::RenameBindings)) ? value : 0;
}

static void ApplyMenuPlacement(const BMessage &m, std::map<uint32, bool> &placement) {
  BMessage edits;
  if (m.FindMessage("menuPlacement", &edits) != B_OK) return;
  if (edits.GetBool("replace", false)) placement.clear();
  uint32 id;
  for (int32 i = 0; edits.FindUInt32("direct", i, &id) == B_OK; ++i)
    placement[id] = true;
  for (int32 i = 0; edits.FindUInt32("grouped", i, &id) == B_OK; ++i)
    placement[id] = false;
  for (int32 i = 0; edits.FindUInt32("default", i, &id) == B_OK; ++i)
    placement.erase(id);
}

void Preferences::Load(const BMessage &m) {
  menuPlacement.clear();
  ApplyMenuPlacement(m, menuPlacement);
  WorkspaceLayout::Load(m);
  int32 opening = m.GetInt32("folderOpening", NewWindow);
  folderOpening = opening >= NewWindow && opening <= Ask ? FolderOpening(opening) : NewWindow;
  tviskiptButtons = m.GetInt32("tviskiptButtons", -1);
  if (tviskiptButtons < -1 || tviskiptButtons > 1)
    tviskiptButtons = -1;
  smidjaButtons = m.GetInt32("smidjaButtons", -1);
  if (smidjaButtons < -1 || smidjaButtons > 1)
    smidjaButtons = -1;
  selectionAction.MakeEmpty();
  m.FindMessage("selectionAction", &selectionAction);
  profiles.Load(m);
  auto readViews = [&](const char *record, const char *key, FolderViews &views) {
    views.clear();
    BMessage item;
    for (int32 i = 0; i < 4096 && m.FindMessage(record, i, &item) == B_OK; ++i) {
      const char *name = item.GetString(key, "");
      const int32 mode = item.GetInt32("mode", -1);
      if (*name && mode >= 0 && mode < ViewModeCount) {
        auto &view = views[name];
        view.mode = mode;
        view.LoadDetails(item);
      }
    }
  };
  readViews("folderView", "path", folderViews);
  readViews("namedFolderLayout", "name", namedFolderLayouts);
  alwaysFolderTabs = m.GetBool("alwaysFolderTabs", false);
  separateWindows = m.GetBool("separateWindows", true);
  embeddedPlayback = m.GetBool("embeddedPlayback", true);
  copyCompletionSound = m.GetBool("copyCompletionSound", false);
  showMediaFolderHints = m.GetBool("showMediaFolderHints", true);
  dismissedMediaHints.clear();
  const char *key = nullptr;
  for (int32 i = 0; m.FindString("dismissMediaHint", i, &key) == B_OK; ++i)
    dismissedMediaHints.insert(key);
  operationsInWindow = m.GetBool("operationsInWindow", false);
  popupFeedback = m.GetBool("popupFeedback", false);
  shortcutHints = m.GetBool("shortcutHints", false);
  commanderKeys = m.GetBool("commanderKeys", false);
  renameBinding = ReadRenameBinding(m, 0);
  icons = m.GetBool("icons", true);
  size = m.GetBool("size", true);
  date = m.GetBool("date", true);
  float fontSize = m.GetFloat("fontSize", be_plain_font->Size());
  font.SetSize(std::isfinite(fontSize) && fontSize >= 8 && fontSize <= 40
                   ? fontSize
                   : 12);
  const char *family = m.GetString("fontFamily", "");
  if (*family)
    font.SetFamilyAndStyle(family, nullptr);
  editor = m.GetString("editor", editor);
  terminal = m.GetString("terminal", terminal);
  folders = m.GetString("folders", "system");
  files = m.GetString("files", "system");
  links = m.GetString("links", "system");
}
void Preferences::ApplyDialog(const BMessage &message) {
  // The dialog edits appearance, launchers and workspace defaults. Keep
  // layout changes made from the main window while the dialog was open.
  Preferences updated = *this;
  updated.Load(message);
  auto layout = CaptureLayout();
  BMessage changes;
  const bool hasChanges = message.FindMessage("layoutChanges", &changes) == B_OK;
  updated.alwaysFolderTabs = alwaysFolderTabs;
  updated.tviskiptButtons = tviskiptButtons;
  updated.smidjaButtons = smidjaButtons;
  for (auto w : {Workspace::tviskipt, Workspace::einn, Workspace::askr,
                 Workspace::smidja}) {
    if (!hasChanges || changes.GetBool(WorkspaceId(w), false))
      layout.SetDefaultMode(w, updated.DefaultMode(w));
  }
  if ((!hasChanges && layout.buttons != updated.buttons) ||
      (hasChanges && changes.GetBool("buttons", false))) {
    layout.buttons = updated.buttons;
    updated.smidjaButtons = updated.tviskiptButtons = -1;
  }
  if (!hasChanges || changes.GetBool("command", false))
    layout.command = updated.command;
  updated.ApplyLayout(layout);
  updated.selectionAction = selectionAction;
  updated.profiles = profiles;
  updated.folderViews = folderViews;
  updated.namedFolderLayouts = namedFolderLayouts;
  updated.dismissedMediaHints = dismissedMediaHints;
  BMessage delta;
  if (message.FindMessage("sharedChanges", &delta) == B_OK) {
    updated.ApplyShared(SharedChanges());
    updated.ApplyShared(delta);
  }
  *this = updated;
}
BMessage Preferences::Save() const {
  BMessage m = SharedChanges();
  m.what = 0;
  WorkspaceLayout::Archive(m);
  m.AddInt32("tviskiptButtons", tviskiptButtons);
  m.AddInt32("smidjaButtons", smidjaButtons);
  profiles.Archive(m);
  auto writeViews = [&](const char *record, const char *key, const FolderViews &views) {
    for (const auto &[name, view] : views) {
      BMessage item;
      item.AddString(key, name.c_str());
      item.AddInt32("mode", view.mode);
      view.StoreDetails(item);
      m.AddMessage(record, &item);
    }
  };
  writeViews("folderView", "path", folderViews);
  writeViews("namedFolderLayout", "name", namedFolderLayouts);
  return m;
}
BMessage Preferences::SharedChanges(const Preferences *before) const {
  BMessage m(kSharedPreferences);
  BMessage placement;
  if (!before) placement.AddBool("replace", true);
  for (const auto &[id, direct] : menuPlacement) {
    if (before) {
      auto previous = before->menuPlacement.find(id);
      if (previous != before->menuPlacement.end() && previous->second == direct) continue;
    }
    placement.AddUInt32(direct ? "direct" : "grouped", id);
  }
  // Send only individually changed commands, not a stale dialog's whole menu.
  if (before) {
    for (const auto &entry : before->menuPlacement)
      if (!menuPlacement.count(entry.first)) placement.AddUInt32("default", entry.first);
  }
  if (!placement.IsEmpty()) m.AddMessage("menuPlacement", &placement);
  if (!before || !selectionAction.HasSameData(before->selectionAction))
    m.AddMessage("selectionAction", &selectionAction);
  if (!before || folderOpening != before->folderOpening)
    m.AddInt32("folderOpening", folderOpening);
  if (!before || separateWindows != before->separateWindows)
    m.AddBool("separateWindows", separateWindows);
  if (!before || embeddedPlayback != before->embeddedPlayback)
    m.AddBool("embeddedPlayback", embeddedPlayback);
  if (!before || showMediaFolderHints != before->showMediaFolderHints)
    m.AddBool("showMediaFolderHints", showMediaFolderHints);
  // Dismissals from different windows accumulate rather than replacing a stale snapshot.
  for (const auto &key : dismissedMediaHints) {
    if (!before || !before->dismissedMediaHints.count(key))
      m.AddString("dismissMediaHint", key.c_str());
  }
  if (!before || copyCompletionSound != before->copyCompletionSound)
    m.AddBool("copyCompletionSound", copyCompletionSound);
  if (!before || operationsInWindow != before->operationsInWindow)
    m.AddBool("operationsInWindow", operationsInWindow);
  if (!before || popupFeedback != before->popupFeedback)
    m.AddBool("popupFeedback", popupFeedback);
  if (!before || shortcutHints != before->shortcutHints)
    m.AddBool("shortcutHints", shortcutHints);
  if (!before || renameBinding != before->renameBinding)
    m.AddInt32("renameBinding", renameBinding);
  if (!before || commanderKeys != before->commanderKeys)
    m.AddBool("commanderKeys", commanderKeys);
  if (!before || alwaysFolderTabs != before->alwaysFolderTabs)
    m.AddBool("alwaysFolderTabs", alwaysFolderTabs);
  if (!before || icons != before->icons)
    m.AddBool("icons", icons);
  if (!before || size != before->size)
    m.AddBool("size", size);
  if (!before || date != before->date)
    m.AddBool("date", date);
  if (!before || editor != before->editor)
    m.AddString("editor", editor);
  if (!before || terminal != before->terminal)
    m.AddString("terminal", terminal);
  if (!before || folders != before->folders)
    m.AddString("folders", folders);
  if (!before || files != before->files)
    m.AddString("files", files);
  if (!before || links != before->links)
    m.AddString("links", links);
  font_family family, previousFamily = {};
  font_style style;
  font.GetFamilyAndStyle(&family, &style);
  if (before)
    before->font.GetFamilyAndStyle(&previousFamily, &style);
  if (!before || strcmp(family, previousFamily) != 0)
    m.AddString("fontFamily", family);
  if (!before || font.Size() != before->font.Size())
    m.AddFloat("fontSize", font.Size());
  return m;
}
void Preferences::ApplyShared(const BMessage &m) {
  ApplyMenuPlacement(m, menuPlacement);
  BMessage action;
  if (m.FindMessage("selectionAction", &action) == B_OK) selectionAction = action;
  int32 opening = m.GetInt32("folderOpening", folderOpening);
  if (opening >= NewWindow && opening <= Ask)
    folderOpening = FolderOpening(opening);
  separateWindows = m.GetBool("separateWindows", separateWindows);
  embeddedPlayback = m.GetBool("embeddedPlayback", embeddedPlayback);
  copyCompletionSound = m.GetBool("copyCompletionSound", copyCompletionSound);
  showMediaFolderHints = m.GetBool("showMediaFolderHints", showMediaFolderHints);
  const char *key = nullptr;
  for (int32 i = 0; m.FindString("dismissMediaHint", i, &key) == B_OK; ++i)
    dismissedMediaHints.insert(key);
  operationsInWindow = m.GetBool("operationsInWindow", operationsInWindow);
  popupFeedback = m.GetBool("popupFeedback", popupFeedback);
  shortcutHints = m.GetBool("shortcutHints", shortcutHints);
  commanderKeys = m.GetBool("commanderKeys", commanderKeys);
  renameBinding = ReadRenameBinding(m, renameBinding);
  alwaysFolderTabs = m.GetBool("alwaysFolderTabs", alwaysFolderTabs);
  icons = m.GetBool("icons", icons);
  size = m.GetBool("size", size);
  date = m.GetBool("date", date);
  editor = m.GetString("editor", editor);
  terminal = m.GetString("terminal", terminal);
  folders = m.GetString("folders", folders);
  files = m.GetString("files", files);
  links = m.GetString("links", links);
  const char *family = nullptr;
  if (m.FindString("fontFamily", &family) == B_OK)
    font.SetFamilyAndStyle(family, nullptr);
  float points;
  if (m.FindFloat("fontSize", &points) == B_OK && std::isfinite(points) &&
      points >= 8 && points <= 40)
    font.SetSize(points);
}
namespace {
constexpr Workspace kSettingsWorkspaces[] = {
    Workspace::einn, Workspace::tviskipt, Workspace::askr, Workspace::smidja};
constexpr uint32 kSettingsCategory = 'stct', kResetMenuDefaults = 'rmdf';
constexpr int32 kAppearancePage = 1;

// Clip to a fixed viewport, but give the page enough height for every
// control. The scroll bar moves the viewport rather than shrinking the page.
class PreferencesWindow : public BWindow {
  BMessenger target;
  Preferences prefs;
  BCardView *pages;
  BPopUpMenu *categories;
  BPopUpMenu *defaultModes[sizeof(kSettingsWorkspaces) /
                           sizeof(kSettingsWorkspaces[0])];
  BPopUpMenu *folderOpening, *operationsPresentation, *feedbackPresentation, *renameShortcut;
  BCheckBox *icons, *size, *date, *buttons, *command, *separateWindows,
            *commanderKeys, *embeddedPlayback, *copySound, *mediaHints, *shortcutHints;
  BTextControl *family, *fontSize, *folders, *files, *links, *editor, *terminal;

  std::map<uint32, BCheckBox *> menuChecks;

  void AddMenuPage(const char *title, const char *menuName) {
    auto *page = new BGroupView(title, B_VERTICAL);
    auto form = BLayoutBuilder::Group<>(page);
    auto reset = new BMessage(kResetMenuDefaults);
    reset->AddString("menu", menuName);
    form.SetInsets(B_USE_WINDOW_SPACING)
        .Add(new WrappedLabel("menu placement help",
            B_TRANSLATE("Check a command to show it directly in the menu. Unchecked commands stay in their groups.")), 0)
        .Add(new BButton("menu defaults", B_TRANSLATE("Restore menu defaults"), reset));
    const char *lastGroup = "";
    for (const auto &entry : Listi::MenuCommands()) {
      if (strcmp(entry.menu, menuName) != 0) continue;
      if (strcmp(lastGroup, entry.group) != 0) {
        lastGroup = entry.group;
        auto heading = new BStringView("menu group", entry.group);
        heading->SetFont(be_bold_font);
        form.Add(heading);
      }
      auto check = new BCheckBox(entry.label, entry.label, nullptr);
      auto choice = prefs.menuPlacement.find(entry.command);
      check->SetValue(choice == prefs.menuPlacement.end() ? entry.defaultDirect : choice->second);
      form.Add(check);
      menuChecks.emplace(entry.command, check);
    }
    form.AddGlue();
    AddPage(page);
  }

  void AddPage(BView *page) {
    auto choose = new BMessage(kSettingsCategory);
    choose->AddInt32("page", categories->CountItems());
    categories->AddItem(new BMenuItem(page->Name(), choose));
    pages->AddChild(new Listi::ScrollableForm(page));
  }

  void SelectPage(int32 index) {
    auto item = categories->ItemAt(index);
    if (!item)
      return;
    item->SetMarked(true);
    pages->CardLayout()->SetVisibleItem(index);
  }

  void Reveal(BView *view) {
    auto item = pages->CardLayout()->VisibleItem();
    if (item)
      static_cast<Listi::ScrollableForm *>(item->View())->Reveal(view);
  }

  void ShowInputError(BTextControl *control, const char *error) {
    SelectPage(kAppearancePage);
    Layout(false);
    control->MakeFocus();
    Reveal(control);
    (new BAlert("invalid setting", error, B_TRANSLATE("OK")))->Go(nullptr);
  }

public:
  PreferencesWindow(BMessenger t, const Preferences &p)
      : BWindow(BRect(0, 0, 560, 300), B_TRANSLATE("Listi settings"), B_TITLED_WINDOW,
                B_AUTO_UPDATE_SIZE_LIMITS | B_NOT_ZOOMABLE),
        target(t), prefs(p) {
    pages = new BCardView("settings pages");
    categories = new BPopUpMenu("Category");
    auto categoryField =
        new BMenuField("settings category", B_TRANSLATE("Category:"), categories);

    auto workspaces = new BGroupView(B_TRANSLATE("Workspaces"), B_VERTICAL);
    auto workspaceLayout = BLayoutBuilder::Group<>(workspaces);
    auto views = workspaceLayout.SetInsets(B_USE_WINDOW_SPACING)
                     .Add(new BStringView("default views",
                                          B_TRANSLATE("Default file view by workspace")))
                     .AddGrid(B_USE_DEFAULT_SPACING, B_USE_SMALL_SPACING);
    int32 index = 0;
    for (Workspace workspace : kSettingsWorkspaces) {
      auto menu = new BPopUpMenu("File views");
      for (int32 mode = 0; mode < ViewModeCount; ++mode)
        menu->AddItem(new BMenuItem(ViewModeLabel(mode), nullptr));
      menu->ItemAt(p.DefaultMode(workspace))->SetMarked(true);
      defaultModes[index] = menu;
      auto field = new BMenuField(WorkspaceId(workspace),
                                  WorkspaceMenuLabel(workspace), menu);
      views.Add(field->CreateLabelLayoutItem(), 0, index)
          .Add(field->CreateMenuBarLayoutItem(), 1, index);
      ++index;
    }
    auto openLayout = new BMessage(kOpenWorkspaceEditor);
    openLayout->AddBool("modules", true);
    auto customize = new BButton("workspace layout",
                                 B_TRANSLATE("Customize current workspace layout…"), openLayout);
    customize->SetTarget(target);
    separateWindows = new BCheckBox(B_TRANSLATE("Open a new window when launching Listi again"), nullptr);
    separateWindows->SetValue(p.separateWindows);
    folderOpening = new BPopUpMenu("folder opening");
    for (const char *label : Preferences::FolderOpeningLabels)
      folderOpening->AddItem(new BMenuItem(label, nullptr));
    folderOpening->ItemAt(p.folderOpening)->SetMarked(true);
    views.End()
        .Add(new BMenuField("external folders", B_TRANSLATE("Open external folders in:"), folderOpening))
        .Add(separateWindows)
        .Add(new WrappedLabel(
            "view precedence",
            B_TRANSLATE("An explicit view saved for a folder takes priority.")), 0)
        .Add(customize)
        .AddGlue();
    AddPage(workspaces);

    icons = new BCheckBox(B_TRANSLATE("Show file icons"), nullptr);
    icons->SetValue(p.icons);
    size = new BCheckBox(B_TRANSLATE("Size column"), nullptr);
    size->SetValue(p.size);
    date = new BCheckBox(B_TRANSLATE("Modified column"), nullptr);
    date->SetValue(p.date);
    buttons = new BCheckBox(B_TRANSLATE("Command button bank"), nullptr);
    buttons->SetValue(p.buttons);
    command = new BCheckBox(B_TRANSLATE("Command field (runs in external terminal)"), nullptr);
    command->SetValue(p.command);
    font_family f;
    font_style s;
    p.font.GetFamilyAndStyle(&f, &s);
    char number[32];
    snprintf(number, sizeof(number), "%.6g", p.font.Size());
    family = new BTextControl("settings font family", B_TRANSLATE("File list font:"), f, nullptr);
    fontSize = new BTextControl("settings font size", B_TRANSLATE("Font size:"), number, nullptr);
    folders = new BTextControl(B_TRANSLATE("Folder color:"), p.folders, nullptr);
    files = new BTextControl(B_TRANSLATE("File color:"), p.files, nullptr);
    links = new BTextControl("settings link color", B_TRANSLATE("Symbolic link color:"),
                             p.links, nullptr);
    editor = new BTextControl("settings editor", B_TRANSLATE("Editor application:"),
                              p.editor, nullptr);
    terminal = new BTextControl("settings terminal", B_TRANSLATE("Terminal application:"),
                                p.terminal, nullptr);

    auto appearance = new BGroupView(B_TRANSLATE("Appearance"), B_VERTICAL);
    BLayoutBuilder::Group<>(appearance)
        .SetInsets(B_USE_WINDOW_SPACING)
        .Add(icons)
        .Add(size)
        .Add(date)
        .AddGrid(B_USE_DEFAULT_SPACING, B_USE_SMALL_SPACING)
        .Add(family->CreateLabelLayoutItem(), 0, 0)
        .Add(family->CreateTextViewLayoutItem(), 1, 0)
        .Add(fontSize->CreateLabelLayoutItem(), 0, 1)
        .Add(fontSize->CreateTextViewLayoutItem(), 1, 1)
        .Add(folders->CreateLabelLayoutItem(), 0, 2)
        .Add(folders->CreateTextViewLayoutItem(), 1, 2)
        .Add(files->CreateLabelLayoutItem(), 0, 3)
        .Add(files->CreateTextViewLayoutItem(), 1, 3)
        .Add(links->CreateLabelLayoutItem(), 0, 4)
        .Add(links->CreateTextViewLayoutItem(), 1, 4)
        .End()
        .Add(new WrappedLabel("color format",
                              B_TRANSLATE("Use system or a color like #B8C4D0.")), 0)
        .AddGlue();
    AddPage(appearance);

    operationsPresentation = new BPopUpMenu("File operations");
    operationsPresentation->AddItem(new BMenuItem(B_TRANSLATE("Integrated"), nullptr));
    operationsPresentation->AddItem(new BMenuItem(B_TRANSLATE("Separate window"), nullptr));
    operationsPresentation->ItemAt(p.operationsInWindow ? 1 : 0)->SetMarked(true);
    feedbackPresentation = new BPopUpMenu("Errors and questions");
    feedbackPresentation->AddItem(new BMenuItem(B_TRANSLATE("In window"), nullptr));
    feedbackPresentation->AddItem(new BMenuItem(B_TRANSLATE("Pop-up dialog"), nullptr));
    feedbackPresentation->ItemAt(p.popupFeedback ? 1 : 0)->SetMarked(true);
    embeddedPlayback = new BCheckBox("embedded playback", B_TRANSLATE("Allow built-in audio and video playback"), nullptr);
    embeddedPlayback->SetValue(p.embeddedPlayback);
    copySound = new BCheckBox("copy completion sound", B_TRANSLATE("Play system sound after a successful copy"), nullptr);
    copySound->SetValue(p.copyCompletionSound);
    mediaHints = new BCheckBox("show media folder hints", B_TRANSLATE("Show media folder suggestions"), nullptr);
    mediaHints->SetValue(p.showMediaFolderHints);
    commanderKeys = new BCheckBox("commander keys", B_TRANSLATE("Commander shortcuts (F3, F5 to F8)"),
                                  nullptr);
    commanderKeys->SetValue(p.commanderKeys);
    shortcutHints = new BCheckBox("shortcut hints", B_TRANSLATE("Show keyboard shortcuts after mouse actions"), nullptr);
    shortcutHints->SetValue(p.shortcutHints);
    renameShortcut = new BPopUpMenu("Rename shortcut");
    for (const auto &binding : Preferences::RenameBindings)
      renameShortcut->AddItem(new BMenuItem(binding.label, nullptr));
    renameShortcut->ItemAt(p.renameBinding)->SetMarked(true);
    auto workflow = new BGroupView(B_TRANSLATE("Workflow"), B_VERTICAL);
    BLayoutBuilder::Group<>(workflow)
        .SetInsets(B_USE_WINDOW_SPACING)
        .Add(new BMenuField("rename shortcut", B_TRANSLATE("Rename shortcut:"), renameShortcut))
        .Add(buttons)
        .Add(command)
        .Add(new BMenuField("operations presentation", B_TRANSLATE("File operations:"),
                            operationsPresentation))
        .Add(new BMenuField("feedback presentation", B_TRANSLATE("Errors and questions:"),
                            feedbackPresentation))
        .Add(copySound).Add(embeddedPlayback).Add(mediaHints)
        .Add(shortcutHints).Add(commanderKeys)
        .Add(new WrappedLabel("commander keys help",
                              B_TRANSLATE("Hold F3 over a folder to peek. F5 Copy, F6 Move, F7 New folder, F8 Move to Trash.")), 0)
        .AddGlue();
    AddPage(workflow);

    auto applications = new BGroupView(B_TRANSLATE("Applications"), B_VERTICAL);
    BLayoutBuilder::Group<>(applications)
        .SetInsets(B_USE_WINDOW_SPACING)
        .AddGrid(B_USE_DEFAULT_SPACING, B_USE_SMALL_SPACING)
        .Add(editor->CreateLabelLayoutItem(), 0, 0)
        .Add(editor->CreateTextViewLayoutItem(), 1, 0)
        .Add(terminal->CreateLabelLayoutItem(), 0, 1)
        .Add(terminal->CreateTextViewLayoutItem(), 1, 1)
        .End()
        .AddGlue();
    AddPage(applications);
    AddMenuPage("Files menu", "Files");
    AddMenuPage("Listi menu", "Listi");

    auto save = new BButton("settings save", B_TRANSLATE("Save"),
                            new BMessage(kApplyPreferences));
    BLayoutBuilder::Group<>(this, B_VERTICAL, B_USE_DEFAULT_SPACING)
        .SetInsets(B_USE_WINDOW_SPACING)
        .Add(categoryField, 0)
        .Add(pages)
        .AddGroup(B_HORIZONTAL)
        .AddGlue()
        .Add(new BButton("settings cancel", B_TRANSLATE("Cancel"),
                         new BMessage(B_QUIT_REQUESTED)))
        .Add(save)
        .End();
    categories->SetTargetForItems(this);
    SelectPage(0);
    SetDefaultButton(save);
    AddShortcut(B_ESCAPE, B_NO_COMMAND_KEY, new BMessage(B_QUIT_REQUESTED));
    AddShortcut('W', B_COMMAND_KEY, new BMessage(B_QUIT_REQUESTED));
    CenterOnScreen();
  }
  void DispatchMessage(BMessage *message, BHandler *handler) override {
    const bool tab = message && message->what == B_KEY_DOWN &&
                     message->GetString("bytes", "")[0] == B_TAB;
    BView *previous = tab ? CurrentFocus() : nullptr;
    BWindow::DispatchMessage(message, handler);
    if (tab && CurrentFocus() != previous)
      Reveal(CurrentFocus());
  }
  void MessageReceived(BMessage *m) override {
    if (m->what == kResetMenuDefaults) {
      for (const auto &entry : Listi::MenuCommands())
        if (strcmp(entry.menu, m->GetString("menu", "")) == 0)
          menuChecks.at(entry.command)->SetValue(entry.defaultDirect);
      return;
    }
    if (m->what == kSettingsCategory) {
      SelectPage(m->GetInt32("page", -1));
      return;
    }
    if (m->what != kApplyPreferences) {
      BWindow::MessageReceived(m);
      return;
    }
    char *end = nullptr;
    float n = strtof(fontSize->Text(), &end);
    if (*end || !std::isfinite(n) || n < 8 || n > 40) {
      ShowInputError(fontSize, "Font size must be 8 to 40.");
      return;
    }
    for (auto c : {folders, files, links}) {
      BString s = c->Text();
      bool valid = s == "system";
      if (s.Length() == 7 && s.ByteAt(0) == '#') {
        valid = true;
        for (int i = 1; i < 7; i++)
          if (!std::isxdigit(static_cast<unsigned char>(s.ByteAt(i))))
            valid = false;
      }
      if (!valid) {
        ShowInputError(c, "Use system or a six-digit color such as #B8C4D0.");
        return;
      }
    }
    BFont selectedFont(prefs.font);
    if (!*family->Text() || strlen(family->Text()) >= sizeof(font_family) ||
        selectedFont.SetFamilyAndStyle(family->Text(), nullptr) != B_OK) {
      ShowInputError(family, "File list font: enter an installed font family.");
      return;
    }
    const Preferences before = prefs;
    for (const auto &entry : Listi::MenuCommands()) {
      const bool direct = menuChecks.at(entry.command)->Value() == B_CONTROL_ON;
      if (direct == entry.defaultDirect)
        prefs.menuPlacement.erase(entry.command);
      else
        prefs.menuPlacement[entry.command] = direct;
    }
    prefs.folderOpening = Preferences::FolderOpening(folderOpening->IndexOf(folderOpening->FindMarked()));
    prefs.separateWindows = separateWindows->Value();
    prefs.operationsInWindow = operationsPresentation->ItemAt(1)->IsMarked();
    prefs.popupFeedback = feedbackPresentation->ItemAt(1)->IsMarked();
    prefs.embeddedPlayback = embeddedPlayback->Value();
    prefs.copyCompletionSound = copySound->Value();
    prefs.showMediaFolderHints = mediaHints->Value();
    prefs.shortcutHints = shortcutHints->Value();
    prefs.renameBinding = renameShortcut->IndexOf(renameShortcut->FindMarked());
    prefs.commanderKeys = commanderKeys->Value();
    prefs.font = selectedFont;
    prefs.font.SetSize(n);
    prefs.icons = icons->Value();
    prefs.size = size->Value();
    prefs.date = date->Value();
    BMessage changes;
    changes.AddBool("buttons", prefs.buttons != (buttons->Value() != 0));
    changes.AddBool("command", prefs.command != (command->Value() != 0));
    prefs.buttons = buttons->Value();
    prefs.command = command->Value();
    prefs.folders = folders->Text();
    prefs.files = files->Text();
    prefs.links = links->Text();
    prefs.editor = editor->Text();
    prefs.terminal = terminal->Text();
    int32 index = 0;
    for (Workspace workspace : kSettingsWorkspaces) {
      auto menu = defaultModes[index++];
      const int32 mode = menu->IndexOf(menu->FindMarked());
      changes.AddBool(WorkspaceId(workspace),
                      prefs.DefaultMode(workspace) != mode);
      prefs.SetDefaultMode(workspace, mode);
    }
    BMessage result = prefs.Save();
    BMessage delta = prefs.SharedChanges(&before);
    result.AddMessage("sharedChanges", &delta);
    result.AddMessage("layoutChanges", &changes);
    result.what = kApplyPreferences;
    target.SendMessage(&result);
    Quit();
  }
};
std::mutex preferencesLock;
std::vector<std::pair<BMessenger, BMessenger>> preferencesWindows;
} // namespace

bool PreferencesOpenFor(BMessenger owner) {
  std::lock_guard<std::mutex> lock(preferencesLock);
  for (const auto &entry : preferencesWindows)
    if (entry.first == owner && entry.second.IsValid())
      return true;
  return false;
}

void OpenPreferences(BMessenger target, const Preferences &prefs) {
  std::lock_guard<std::mutex> lock(preferencesLock);
  for (auto it = preferencesWindows.begin(); it != preferencesWindows.end();) {
    if (!it->second.IsValid()) {
      it = preferencesWindows.erase(it);
      continue;
    }
    if (it->first == target && it->second.LockTarget()) {
      BLooper *looper = nullptr;
      it->second.Target(&looper);
      static_cast<BWindow *>(looper)->Activate();
      looper->Unlock();
      return;
    }
    ++it;
  }
  auto window = new PreferencesWindow(target, prefs);
  preferencesWindows.emplace_back(target, BMessenger(window));
  window->Show();
}
