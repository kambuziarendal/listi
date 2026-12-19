// SPDX-License-Identifier: MIT
#include "PluginLoader.h"
#include "WorkspaceEditor.h"
#include "WorkspaceActions.h"
#include "Common.h"
#include "WorkspaceLayout.h"

#include <Button.h>
#include <FilePanel.h>
#include <Path.h>
#include "OpenWith.h"
#include "SelectionLibrary.h"
#include "ToolbarEditor.h"
#include <CheckBox.h>
#include <GroupView.h>
#include <LayoutBuilder.h>
#include <ListView.h>
#include <MenuField.h>
#include <MenuItem.h>
#include <PopUpMenu.h>
#include "AdaptiveScrollView.h"
#include <StringItem.h>
#include <StringView.h>
#include <TabView.h>
#include <TextControl.h>
#include <TextView.h>
#include <Window.h>

#include <algorithm>
#include <exception>
#include <optional>
#include <stdexcept>
#include <initializer_list>
#include <string>
#include <utility>
#include <vector>
#include <Catalog.h>

#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "WorkspaceEditor"


namespace {
constexpr uint32 kActionSelection = 'wasl';
constexpr uint32 kAddAction = 'waad';
constexpr uint32 kRemoveAction = 'warm';
constexpr uint32 kActionEarlier = 'waup';
constexpr uint32 kActionLater = 'wadn';
constexpr uint32 kProfileSelection = 'wpsl';
constexpr uint32 kAddProfile = 'wpad';
constexpr uint32 kLoadProfile = 'wpld';
constexpr uint32 kUpdateProfile = 'wpup';
constexpr uint32 kRenameProfile = 'wprn';
constexpr uint32 kRemoveProfile = 'wprm';
constexpr uint32 kShowBankChanged = 'wsbc';
constexpr uint32 kReset = 'wrst';
constexpr uint32 kSave = 'wsav';

BScrollView *ScrollList(const char *name, BListView *list) {
  auto scroll = new Listi::AdaptiveScrollView(name, list, true);
  scroll->SetExplicitMinSize(BSize(155, 125));
  scroll->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNLIMITED));
  return scroll;
}

void ClearList(BListView *list) {
  while (auto item = list->RemoveItem(int32(0)))
    delete item;
}

// BListView does not own the BListItems added to it.
class WorkspaceList : public BListView {
public:
  using BListView::BListView;
  ~WorkspaceList() override { ClearList(this); }
};

void AddLabel(BListView *list, const char *label) {
  list->AddItem(new BStringItem(label));
}

void SelectRow(BListView *list, int32 index) {
  if (list->Parent())
    list->Parent()->InvalidateLayout();
  if (index >= 0 && index < list->CountItems()) {
    list->Select(index);
    list->ScrollToSelection();
  }
}

BMenuField *Choice(const char *label,
                   std::initializer_list<const char *> choices) {
  auto menu = new BPopUpMenu(label, true, true);
  for (auto choice : choices)
    menu->AddItem(new BMenuItem(choice, nullptr));
  return new BMenuField(label, B_TRANSLATE_NOCOLLECT(label), menu);
}

int32 SelectedChoice(BMenuField *field) {
  auto menu = field->Menu();
  return menu->IndexOf(menu->FindMarked());
}

void SetChoice(BMenuField *field, int32 choice) {
  field->Menu()->ItemAt(choice)->SetMarked(true);
}

class WorkspaceEditor : public BWindow {
  BMessenger target;
  bool awaitingApply = false;
  WorkspaceLayout layout;
  WorkspaceProfiles profiles;
  BListView *available, *actions, *profileList;
  BStringView *bankHint;
  BButton *add, *remove, *earlier, *later;
  BButton *loadProfile, *updateProfile, *renameProfile, *removeProfile;
  BMenuField *panelArrangement, *bankZone, *commandZone, *previewZone;
  BMenuField *modeChoice, *sizeChoice;
  BCheckBox *showInspector;
  BMenuField *treeZone, *filterZone, *leftSidebar, *rightSidebar;
  BCheckBox *showBank, *showCommand, *adaptive, *fullBank;
  BTextControl *profileName, *actionName, *actionPath;
  BMessage originalAction;
  std::vector<BMessage> library;
  int activeAction=-1;
  BMenuField *actionChoice;
  ToolbarEditor *barEditor=nullptr;
  BTabView *tabs;
  std::optional<WorkspaceLayout> previousLayout;
  void StoreAction() {
    BMessage empty;
    auto action=Listi::ConfigureSelectionAction(actionName->Text(),actionPath->Text(),
                                                activeAction<0?empty:library.at(activeAction));
    if(action.IsEmpty()) {
      if(activeAction>=0)library.erase(library.begin()+activeAction);
      activeAction=-1;
    } else if(activeAction<0) {
      if(library.size()>=64)throw std::runtime_error(B_TRANSLATE("Maximum 64 user actions."));
      activeAction=library.size();library.push_back(action);
    } else library[activeAction]=action;
  }
  void ShowAction() {
    auto menu=actionChoice->Menu();
    while(auto old=menu->RemoveItem(int32(0)))delete old;
    for(size_t i=0;i<library.size();++i){
      auto msg=new BMessage('uasl');msg->AddInt64("id",library[i].GetInt64("id",0));
      auto choice=new BMenuItem(library[i].GetString("label",""),msg);menu->AddItem(choice);
      if(int(i)==activeAction)choice->SetMarked(true);
    }
    actionName->SetText(activeAction<0?"":library[activeAction].GetString("label",""));
    actionPath->SetText(activeAction<0?"":library[activeAction].GetString("path",""));
    if(barEditor)barEditor->Reload();
  }
  std::unique_ptr<BFilePanel> appPicker;
  BStringView *workspaceLabel, *status;
  std::vector<int32> availableActions;

  void UpdateActionButtons() {
    int32 index = actions->CurrentSelection();
    const bool legacy = !layout.toolbars.customized;
    bankHint->SetText(legacy ? B_TRANSLATE("Default file actions") : B_TRANSLATE("Named toolbars are active. Edit their buttons on the Toolbars tab."));
    add->SetEnabled(legacy && available->CurrentSelection() >= 0);
    remove->SetEnabled(legacy && index >= 0);
    earlier->SetEnabled(legacy && index > 0);
    later->SetEnabled(legacy && index >= 0 && index + 1 < actions->CountItems());
  }

  void RefreshActions(int32 selected = -1, int32 remaining = -1) {
    ClearList(available);
    ClearList(actions);
    availableActions.clear();
    for (auto id : layout.actionButtons)
      AddLabel(actions, ActionText(kWorkspaceActions[id].description));
    for (int32 id = 0; id < WorkspaceLayout::ActionButtonCount; ++id) {
      if (std::find(layout.actionButtons.begin(), layout.actionButtons.end(),
                    id) == layout.actionButtons.end()) {
        availableActions.push_back(id);
        AddLabel(available, ActionText(kWorkspaceActions[id].description));
      }
    }
    SelectRow(actions, selected);
    SelectRow(available, remaining);
    UpdateActionButtons();
  }

  void EditActions(uint32 action) {
    auto &order = layout.actionButtons;
    int32 index = actions->CurrentSelection();
    if (action == kAddAction) {
      int32 from = available->CurrentSelection();
      if (from < 0 || from >= int32(availableActions.size()))
        return;
      order.push_back(availableActions[from]);
      RefreshActions(int32(order.size()) - 1,
                     std::min(from, int32(availableActions.size()) - 2));
      return;
    }
    if (index < 0 || index >= int32(order.size()))
      return;
    if (action == kRemoveAction) {
      order.erase(order.begin() + index);
      RefreshActions(std::min(index, int32(order.size()) - 1),
                     available->CurrentSelection());
      return;
    }
    const int32 next = index + (action == kActionEarlier ? -1 : 1);
    if (next >= 0 && next < int32(order.size())) {
      std::swap(order[index], order[next]);
      RefreshActions(next, available->CurrentSelection());
    }
  }

  void ShowModules() {
    // All placement fields are retained independently of their visibility.
    SetChoice(modeChoice,int(layout.workspace));
    SetChoice(sizeChoice,0);
    showInspector->SetValue(layout.Preview());
    SetChoice(panelArrangement, layout.panelsStacked ? 1 : 0);
    SetChoice(bankZone, layout.bankTop ? 1 : 0);
    SetChoice(commandZone, layout.commandTop ? 1 : 0);
    SetChoice(previewZone, layout.inspectorLeft ? 1 : 0);
    SetChoice(treeZone, layout.treeRight ? 1 : 0);
    SetChoice(filterZone, layout.filterBottom ? 1 : 0);
    SetChoice(leftSidebar, static_cast<int32>(layout.smidjaSidebar[0]));
    SetChoice(rightSidebar, static_cast<int32>(layout.smidjaSidebar[1]));
    showBank->SetValue(layout.buttons ? B_CONTROL_ON : B_CONTROL_OFF);
    fullBank->SetEnabled(!layout.toolbars.customized && layout.buttons);
    bankZone->SetEnabled(!layout.toolbars.customized);
    adaptive->SetEnabled(!layout.toolbars.customized);
    fullBank->SetValue(layout.fullActionButtons ? B_CONTROL_ON : B_CONTROL_OFF);
    showCommand->SetValue(layout.command ? B_CONTROL_ON : B_CONTROL_OFF);
    adaptive->SetValue(layout.adaptive ? B_CONTROL_ON : B_CONTROL_OFF);
  }

  void ReadModules() {
    layout.workspace=Workspace(SelectedChoice(modeChoice));
    layout.SetPreview(showInspector->Value()==B_CONTROL_ON);
    const int ratio=SelectedChoice(sizeChoice);
    if(ratio>0){
      const float first=ratio==1?0.5f:ratio==2?0.67f:0.33f;
      const float panels=1-layout.splitWeights[2];
      layout.splitWeights[0]=panels*first;
      layout.splitWeights[1]=panels*(1-first);
    }
    layout.panelsStacked = SelectedChoice(panelArrangement) == 1;
    layout.bankTop = SelectedChoice(bankZone) == 1;
    layout.commandTop = SelectedChoice(commandZone) == 1;
    layout.inspectorLeft = SelectedChoice(previewZone) == 1;
    layout.treeRight = SelectedChoice(treeZone) == 1;
    layout.filterBottom = SelectedChoice(filterZone) == 1;
    layout.SetSidebar(Workspace::smidja, 0,
                      static_cast<SidebarMode>(SelectedChoice(leftSidebar)));
    layout.SetSidebar(Workspace::smidja, 1,
                      static_cast<SidebarMode>(SelectedChoice(rightSidebar)));
    layout.buttons = showBank->Value() == B_CONTROL_ON;
    layout.fullActionButtons = fullBank->Value() == B_CONTROL_ON;
    layout.command = showCommand->Value() == B_CONTROL_ON;
    layout.adaptive = adaptive->Value() == B_CONTROL_ON;
  }

  void UpdateProfileButtons() {
    const bool selected = Listi::ToolsPlugin() && profileList->CurrentSelection() >= 0;
    for (auto button :
         {loadProfile, updateProfile, renameProfile, removeProfile})
      button->SetEnabled(selected);
  }

  void RefreshProfiles(int32 selected = -1) {
    ClearList(profileList);
    for (const auto &profile : profiles.Items())
      AddLabel(profileList, profile.name.c_str());
    SelectRow(profileList, selected);
    UpdateProfileButtons();
  }

  void ShowLayout() {
    RefreshActions();
    ShowModules();
    if(barEditor)barEditor->Reload();
    workspaceLabel->SetText(WorkspaceMenuLabel(layout.workspace));
  }

  void EditProfiles(uint32 action) {
    const auto *tools = Listi::ToolsPlugin();
    if (!tools) {
      status->SetText(Listi::PluginIssue(Listi::Capability::Tools).c_str());
      return;
    }
    ReadModules();
    const auto &items = profiles.Items();
    const int32 selected = profileList->CurrentSelection();
    if (action != kAddProfile &&
        (selected < 0 || selected >= int32(items.size())))
      return;
    try {
      char normalized[81] = {};
      if (action == kAddProfile || action == kRenameProfile) {
        const std::string raw(profileName->Text());
        if (!tools->profileName(raw.data(), raw.size(), normalized, sizeof(normalized)))
          throw std::runtime_error("Use a profile name of 1 to 80 bytes without control characters.");
      }
      switch (action) {
      case kAddProfile:
        profiles.Add(normalized, layout);
        RefreshProfiles(int32(items.size()) - 1);
        profileName->SetText("");
        status->SetText(B_TRANSLATE("Profile created. Click Save to keep it."));
        break;
      case kLoadProfile:
        layout = items[selected].layout;
        ShowLayout();
        status->SetText(
            B_TRANSLATE("Profile loaded into the draft. Click Save to apply it."));
        break;
      case kUpdateProfile:
        profiles.Update(items[selected].name, layout);
        status->SetText(B_TRANSLATE("Profile updated. Click Save to keep the change."));
        break;
      case kRenameProfile: {
        const std::string oldName = items[selected].name;
        profiles.Rename(oldName, normalized);
        RefreshProfiles(selected);
        profileName->SetText("");
        status->SetText(B_TRANSLATE("Profile renamed. Click Save to keep the change."));
        break;
      }
      case kRemoveProfile: {
        const std::string name = items[selected].name;
        profiles.Remove(name);
        RefreshProfiles(std::min(selected, int32(items.size()) - 1));
        status->SetText(
            B_TRANSLATE("Profile removed from the draft. Click Save to delete it."));
        break;
      }
      }
    } catch (const std::exception &error) {
      status->SetText(error.what());
      if (action == kAddProfile || action == kRenameProfile)
        profileName->MakeFocus();
    }
  }

  void Save() {
    ReadModules();
    BMessage apply(kApplyWorkspaceEditor), savedLayout, savedProfiles;
    try {
      StoreAction();
      auto action = SaveSelectionLibrary(library);
      if (!action.HasSameData(originalAction)) {
        if (apply.AddMessage("originalAction", &originalAction) != B_OK ||
            apply.AddMessage("selectionAction", &action) != B_OK)
          throw std::runtime_error(B_TRANSLATE("Could not save the selection action."));
      }
    } catch (const std::exception &e) {
      status->SetText(e.what());
      return;
    }
    layout.Archive(savedLayout);
    profiles.Archive(savedProfiles);
    if (apply.AddMessage("layout", &savedLayout) == B_OK &&
        apply.AddMessage("profiles", &savedProfiles) == B_OK &&
        target.SendMessage(&apply, this, 0) == B_OK) {
      awaitingApply = true;
      // Let the main window ask about unsaved documents without discarding our draft.
      Hide();
    } else {
      status->SetText(B_TRANSLATE("Could not send workspace changes. Try again or cancel."));
    }
  }

  BGroupView *ActionPage() {
    available = new WorkspaceList("available actions", B_SINGLE_SELECTION_LIST);
    actions = new WorkspaceList("visible actions", B_SINGLE_SELECTION_LIST);
    for (auto list : {available, actions}) {
      list->SetSelectionMessage(new BMessage(kActionSelection));
      list->SetTarget(this);
    }
    available->SetInvocationMessage(new BMessage(kAddAction));
    actions->SetInvocationMessage(new BMessage(kRemoveAction));
    add = new BButton("add action", B_TRANSLATE("Add →"), new BMessage(kAddAction));
    remove =
        new BButton("remove action", B_TRANSLATE("← Remove"), new BMessage(kRemoveAction));
    earlier =
        new BButton("move action up", B_TRANSLATE("Move up"), new BMessage(kActionEarlier));
    later = new BButton("move action down", B_TRANSLATE("Move down"),
                        new BMessage(kActionLater));

    fullBank = new BCheckBox("full action buttons", B_TRANSLATE("Use full action buttons"), nullptr);
    bankHint = new BStringView("action bank origin", "");
    auto page = new BGroupView(B_TRANSLATE("Action buttons"), B_VERTICAL);
    BLayoutBuilder::Group<>(page, B_VERTICAL, 8)
        .SetInsets(B_USE_WINDOW_SPACING)
        .Add(bankHint)
        .Add(fullBank)
        .AddGroup(B_HORIZONTAL, 8)
        .AddGroup(B_VERTICAL, 5)
        .Add(new BStringView("available label", B_TRANSLATE("Available actions")))
        .Add(ScrollList("available actions scroll", available))
        .End()
        .AddGroup(B_VERTICAL, 5)
        .AddGlue()
        .Add(add)
        .Add(remove)
        .AddGlue()
        .End()
        .AddGroup(B_VERTICAL, 5)
        .Add(new BStringView("visible label", B_TRANSLATE("Button order")))
        .Add(ScrollList("visible actions scroll", actions))
        .End()
        .AddGroup(B_VERTICAL, 5)
        .AddGlue()
        .Add(earlier)
        .Add(later)
        .AddGlue()
        .End()
        .End();
    RefreshActions();
    return page;
  }

  BGroupView *ModulePage() {
    modeChoice=Choice(B_TRANSLATE_MARK("Workspace:"),{WorkspaceTitle(Workspace::tviskipt),WorkspaceTitle(Workspace::einn),
      WorkspaceTitle(Workspace::askr),WorkspaceTitle(Workspace::smidja)});
    sizeChoice=Choice(B_TRANSLATE_MARK("Panel proportions:"),{B_TRANSLATE("Keep current sizes"),B_TRANSLATE("Equal panels"),B_TRANSLATE("Wider first panel"),B_TRANSLATE("Wider second panel")});
    showInspector=new BCheckBox("show inspector",B_TRANSLATE("Show inspector"),nullptr);
    showBank = new BCheckBox("show action buttons", B_TRANSLATE("Show action buttons"),
                             new BMessage(kShowBankChanged));
    showCommand = new BCheckBox(B_TRANSLATE("Show command field"), nullptr);
    panelArrangement =
        Choice(B_TRANSLATE_MARK("File panel arrangement:"), {B_TRANSLATE("Side by side"), B_TRANSLATE("Stacked")});
    bankZone =
        Choice(B_TRANSLATE_MARK("Action buttons:"), {B_TRANSLATE("Below file panels"), B_TRANSLATE("Above file panels")});
    commandZone =
        Choice(B_TRANSLATE_MARK("Command field:"), {B_TRANSLATE("Below file panels"), B_TRANSLATE("Above file panels")});
    commandZone->SetToolTip(B_TRANSLATE("This field runs a command in an external terminal. "
                           "Move the Listi CLI with its own position button."));
    previewZone =
        Choice(B_TRANSLATE_MARK("Preview position:"), {B_TRANSLATE("After file panels"), B_TRANSLATE("Before file panels")});
    previewZone->SetToolTip(
        B_TRANSLATE("After means right (side by side) or bottom (stacked)."));
    treeZone = Choice(B_TRANSLATE_MARK("Navigation sidebar side:"),
                      {B_TRANSLATE("Left within panel"), B_TRANSLATE("Right within panel")});
    filterZone = Choice(B_TRANSLATE_MARK("Name filter:"), {B_TRANSLATE("Above file list"), B_TRANSLATE("Below file list")});
    const auto sidebarChoices = {SidebarModeLabel(SidebarMode::Hidden),
                                 SidebarModeLabel(SidebarMode::FolderTree),
                                 SidebarModeLabel(SidebarMode::Favorites),
                                 SidebarModeLabel(SidebarMode::ShortcutsAndTree),
                                 SidebarModeLabel(SidebarMode::Shelf),
                                 SidebarModeLabel(SidebarMode::RecentFolders)};
    leftSidebar = Choice(B_TRANSLATE_MARK("Workbench first sidebar:"), sidebarChoices);
    rightSidebar = Choice(B_TRANSLATE_MARK("Workbench second sidebar:"), sidebarChoices);
    adaptive =
        new BCheckBox("adaptive workspace",
                      B_TRANSLATE("Wrap full action buttons in narrow windows"), nullptr);
    adaptive->SetToolTip(
        B_TRANSLATE("Uses three columns and shorter button labels without moving panels."));

    auto page = new BGroupView(B_TRANSLATE("Modules"), B_VERTICAL);
    // The grid builder points back to this one, so it must not be a temporary.
    BLayoutBuilder::Group<> root(page, B_VERTICAL, 8);
    root.SetInsets(B_USE_WINDOW_SPACING)
        .AddGroup(B_HORIZONTAL, 15)
        .Add(showBank)
        .Add(showCommand)
        .Add(showInspector)
        .AddGlue()
        .End();
    auto choices = root.AddGrid(B_USE_DEFAULT_SPACING, B_USE_SMALL_SPACING);
    int32 row = 0;
    for (auto field : {modeChoice, sizeChoice, panelArrangement, bankZone, commandZone, previewZone,
                       treeZone, filterZone, leftSidebar, rightSidebar}) {
      choices.Add(field->CreateLabelLayoutItem(), 0, row)
          .Add(field->CreateMenuBarLayoutItem(), 1, row);
      ++row;
    }
    choices.End().Add(adaptive).AddGlue();
    ShowModules();
    return page;
  }

  BGroupView *ProfilePage() {
    profileList = new WorkspaceList("saved profiles", B_SINGLE_SELECTION_LIST);
    profileList->SetSelectionMessage(new BMessage(kProfileSelection));
    profileList->SetInvocationMessage(new BMessage(kLoadProfile));
    profileList->SetTarget(this);
    profileName =
        new BTextControl("profile name", B_TRANSLATE("Profile name:"), "", nullptr);
    profileName->TextView()->SetMaxBytes(128);
    auto addProfile =
        new BButton("create profile", B_TRANSLATE("Create"), new BMessage(kAddProfile));
    loadProfile =
        new BButton("load profile", B_TRANSLATE("Load"), new BMessage(kLoadProfile));
    updateProfile =
        new BButton("update profile", B_TRANSLATE("Update"), new BMessage(kUpdateProfile));
    renameProfile =
        new BButton("rename profile", B_TRANSLATE("Rename"), new BMessage(kRenameProfile));
    removeProfile =
        new BButton("delete profile", B_TRANSLATE("Delete"), new BMessage(kRemoveProfile));
    const auto issue = Listi::PluginIssue(Listi::Capability::Tools);
    addProfile->SetEnabled(issue.empty());
    addProfile->SetToolTip(B_TRANSLATE("Save the current draft as a new named profile."));
    loadProfile->SetToolTip(
        B_TRANSLATE("Replace the current draft with the selected profile."));
    updateProfile->SetToolTip(
        B_TRANSLATE("Replace the selected profile's layout with this draft."));
    renameProfile->SetToolTip(
        B_TRANSLATE("Give the selected profile the name entered above."));

    if (!issue.empty())
      for (auto *button : {addProfile, loadProfile, updateProfile, renameProfile, removeProfile})
        button->SetToolTip(issue.c_str());
    auto page = new BGroupView(B_TRANSLATE("Profiles"), B_VERTICAL);
    BLayoutBuilder::Group<>(page, B_VERTICAL, 8)
        .SetInsets(B_USE_WINDOW_SPACING)
        .Add(ScrollList("profiles scroll", profileList))
        .AddGroup(B_HORIZONTAL, 8)
        .Add(profileName)
        .Add(addProfile)
        .Add(renameProfile)
        .End()
        .AddGroup(B_HORIZONTAL, 8)
        .Add(loadProfile)
        .Add(updateProfile)
        .Add(removeProfile)
        .AddGlue()
        .End();
    RefreshProfiles();
    return page;
  }

public:
  WorkspaceEditor(BMessenger owner, const Preferences &prefs, bool showModules)
      : BWindow(BRect(0, 0, 625, 430), B_TRANSLATE("Customize workspace"), B_MODAL_WINDOW,
                B_ASYNCHRONOUS_CONTROLS | B_AUTO_UPDATE_SIZE_LIMITS |
                    B_NOT_ZOOMABLE),
        target(owner), layout(prefs.CaptureLayout()), profiles(prefs.profiles) {
    tabs = new BTabView("workspace tabs", B_WIDTH_FROM_LABEL);
    tabs->AddTab(ActionPage());
    tabs->AddTab(ModulePage());
    tabs->AddTab(ProfilePage());
    originalAction = prefs.selectionAction;
    library=SelectionLibrary(originalAction);
    activeAction=library.empty()?-1:0;
    actionChoice=new BMenuField("saved actions",B_TRANSLATE("Saved action:"),new BPopUpMenu("actions"));
    auto userPage = new BGroupView(B_TRANSLATE("Selection action"), B_VERTICAL);
    actionName = new BTextControl("action name", B_TRANSLATE("Button name:"), originalAction.GetString("label", ""), nullptr);
    actionPath = new BTextControl("action path", B_TRANSLATE("Application:"), originalAction.GetString("path", ""), nullptr);
    BLayoutBuilder::Group<>(userPage, B_VERTICAL, 8).SetInsets(B_USE_WINDOW_SPACING)
        .Add(actionChoice).Add(actionName).Add(actionPath)
        .Add(new BButton("choose application", B_TRANSLATE("Choose application…"), new BMessage('uapk')))
        .Add(new BButton("new selection action",B_TRANSLATE("New action"),new BMessage('uane')))
        .Add(new BButton("keep selection action",B_TRANSLATE("Keep in draft"),new BMessage('uake')))
        .Add(new BButton("remove selection action", B_TRANSLATE("Remove action"), new BMessage('uarm'))).AddGlue();
    tabs->AddTab(userPage);
    barEditor=new ToolbarEditor(layout,library);tabs->AddTab(barEditor);
    // The view keeps its stable name; only the tab text is translated.
    tabs->TabAt(tabs->CountTabs()-1)->SetLabel(B_TRANSLATE("Toolbars"));
    ShowAction();
    workspaceLabel = new BStringView("draft workspace",
                                     WorkspaceMenuLabel(layout.workspace));
    status = new BStringView("workspace status", "");
    status->SetExplicitMinSize(BSize(0, B_SIZE_UNSET));
    status->SetTruncation(B_TRUNCATE_END);
    auto reset = new BButton(B_TRANSLATE("Reset layout"), new BMessage(kReset));
    reset->SetToolTip(B_TRANSLATE("Restore the default layout without deleting profiles."));
    BLayoutBuilder::Group<>(this, B_VERTICAL, 8)
        .SetInsets(B_USE_WINDOW_SPACING)
        .Add(workspaceLabel)
        .Add(tabs)
        .Add(status)
        .AddGroup(B_HORIZONTAL, 8)
        .Add(reset)
        .Add(new BButton("undo layout", B_TRANSLATE("Undo layout change"),new BMessage('tbun')))
        .AddGlue()
        .Add(new BButton("cancel workspace", B_TRANSLATE("Cancel"),
                         new BMessage(B_QUIT_REQUESTED)))
        .Add(new BButton("save workspace", B_TRANSLATE("Save"), new BMessage(kSave)))
        .End();
    GetLayout()->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNLIMITED));
    AddShortcut(B_ESCAPE, B_NO_COMMAND_KEY, new BMessage(B_QUIT_REQUESTED));
    if (showModules)
      tabs->Select(1);
    CenterOnScreen();
    Show();
  }

  void MessageReceived(BMessage *message) override {
    if (awaitingApply) {
      if (message->what == kWorkspaceEditApplied) {
        Quit();
      } else if (message->what == kWorkspaceEditRejected || message->what == B_NO_REPLY) {
        awaitingApply = false;
        status->SetText(B_TRANSLATE("Workspace changes were not applied. Your draft is still open."));
        Show();
        Activate();
      } else if (message->what != kSave) {
        BWindow::MessageReceived(message);
      }
      return;
    }
    // Do not save an incomplete toolbar or replace the layout under its draft.
    if (barEditor->Creating() &&
        (message->what == kSave || message->what == kLoadProfile ||
         message->what == kAddProfile || message->what == kUpdateProfile ||
         message->what == kReset || message->what == 'tbun')) {
      tabs->Select(4);
      status->SetText(B_TRANSLATE("Create or cancel the new toolbar first."));
      return;
    }
    switch (message->what) {
    case 'uane': case 'uake': case 'uasl':
      try {
        StoreAction();
        if(message->what=='uane') activeAction=-1;
        if(message->what=='uasl') {
          const auto id=message->GetInt64("id",0);
          for(size_t i=0;i<library.size();++i)if(library[i].GetInt64("id",0)==id)activeAction=i;
        }
        ShowAction();
        status->SetText(B_TRANSLATE("Draft only. Save to apply changes."));
      } catch(const std::exception &e){status->SetText(e.what());}
      break;
    case 'tbun':
      if(previousLayout){std::swap(layout,*previousLayout);ShowLayout();}
      break;
    case 'tbcr': case 'tbca': case 'tbsl': case 'tbit': case 'tbne': case 'tbup': case 'tbrm': case 'tbpr':
    case 'tbnx': case 'tbad': case 'tblb': case 'tbdl': case 'tbmv': case 'tbip': case 'tbin':
      try {
        ReadModules();
        auto before = layout;
        if (barEditor->Change(*message))
          previousLayout = std::move(before);
        UpdateActionButtons();
        fullBank->SetEnabled(!layout.toolbars.customized && layout.buttons);
        bankZone->SetEnabled(!layout.toolbars.customized);
        adaptive->SetEnabled(!layout.toolbars.customized);
        status->SetText(barEditor->Creating() ? B_TRANSLATE("New toolbar. Choose Create toolbar or Cancel new toolbar.")
                                             : B_TRANSLATE("Toolbar draft. Save to apply, Cancel to discard."));
      } catch(const std::exception &e){status->SetText(e.what());}
      break;
    case 'uapk': {
      if (!appPicker) {
        BMessenger owner(this);
        entry_ref apps;
        BMessage chosen('uapp');
        appPicker = std::make_unique<BFilePanel>(B_OPEN_PANEL, &owner,
            get_ref_for_path("/boot/system/apps", &apps) == B_OK ? &apps : nullptr,
            B_FILE_NODE, false, &chosen);
      }
      appPicker->Show();
      break;
    }
    case 'uapp': {
      entry_ref ref;
      if (message->FindRef("refs", &ref) == B_OK) {
        BPath path(&ref);
        if (path.InitCheck() == B_OK) actionPath->SetText(path.Path());
      }
      break;
    }
    case 'uarm':
      if(activeAction>=0)library.erase(library.begin()+activeAction);
      activeAction=-1;ShowAction();
      actionName->SetText("");
      actionPath->SetText("");
      break;
    case kShowBankChanged:
      fullBank->SetEnabled(!layout.toolbars.customized && showBank->Value() == B_CONTROL_ON);
      break;
    case kActionSelection:
      UpdateActionButtons();
      break;
    case kAddAction:
    case kRemoveAction:
    case kActionEarlier:
    case kActionLater:
      if (!layout.toolbars.customized) EditActions(message->what);
      break;
    case kProfileSelection:
      UpdateProfileButtons();
      break;
    case kAddProfile:
    case kLoadProfile:
    case kUpdateProfile:
    case kRenameProfile:
    case kRemoveProfile:
      EditProfiles(message->what);
      break;
    case kReset:
      ReadModules();previousLayout=layout;
      layout = WorkspaceLayout();
      ShowLayout();
      status->SetText(B_TRANSLATE("Default layout restored in draft. Profiles unchanged."));
      break;
    case kSave:
      Save();
      break;
    default:
      BWindow::MessageReceived(message);
    }
  }
};
}

void OpenWorkspaceEditor(BMessenger target, const Preferences &prefs,
                         bool showModules) {
  new WorkspaceEditor(target, prefs, showModules);
}
