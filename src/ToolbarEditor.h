// SPDX-License-Identifier: MIT
#pragma once
#include "WorkspaceActions.h"
#include "ViewVisibility.h"
#include <Button.h>
#include <CheckBox.h>
#include <GroupView.h>
#include <LayoutBuilder.h>
#include <MenuField.h>
#include <MenuItem.h>
#include <OS.h>
#include <PopUpMenu.h>
#include <TextControl.h>
#include <algorithm>
#include <optional>
#include <stdexcept>

class ToolbarEditor : public BGroupView {
  WorkspaceLayout &layout;
  const std::vector<BMessage> &actions;
  BMenuField *bars, *items, *commands, *docks, *destination;
  BTextControl *name, *alias;
  BCheckBox *shown;
  int selected=0, item=0;
  int64 nextId=real_time_clock_usecs();
  ToolbarLayout preview;
  // Only explicit creation moves these buttons into the workspace draft.
  std::optional<NamedToolbar> newBar;
  int previousItem = 0;
  int64 revision = 0;
  std::vector<BButton *> buttons;
  BGroupView *existingActions, *createActions, *transferActions;


  ToolbarLayout DraftBars() const {
    ToolbarLayout draft = layout.toolbars;
    if (!draft.customized) {
      NamedToolbar bank{1, "File actions",
                        layout.bankTop ? ToolbarDock::Top : ToolbarDock::Bottom, true, {}};
      int64 id = 2;
      for (auto command : layout.fullActionButtons ? layout.actionButtons : kCompactWorkspaceActions)
        bank.items.push_back({id++, command, {}});
      if (!actions.empty())
        bank.items.push_back({id, actions.front().GetInt64("id", 0), {}});
      draft.bars.push_back(std::move(bank));
    }
    return draft;
  }

  int64 Id() {
    // Imported IDs can be arbitrary, including INT64_MAX. Do not add to them.
    for (;;) {
      const int64 candidate = nextId++;
      bool used = false;
      for (const auto &bar : preview.bars) {
        if (bar.id == candidate) used = true;
        for (const auto &entry : bar.items)
          if (entry.id == candidate) used = true;
      }
      if (!used) return candidate;
    }
  }
  static BMenuField *Field(const char *name) {
    return new BMenuField(name,name,new BPopUpMenu(name));
  }
  static int Pick(BMenuField *f) {return f->Menu()->IndexOf(f->Menu()->FindMarked());}
  static void Clear(BMenuField *field, const char *emptyLabel) {
    while (auto *entry = field->Menu()->RemoveItem(int32(0)))
      delete entry;
    // Removing the marked item does not reset Haiku's displayed menu label.
    field->MenuItem()->SetLabel(emptyLabel);
  }
  void Option(BMenuField *f,const char *label,int index,int active,uint32 command=0) {
    auto message=new BMessage(command); message->AddInt32("index",index);
    message->AddInt64("toolbarRevision", revision);
    auto entry=new BMenuItem(label,message); f->Menu()->AddItem(entry);
    if(index==active) entry->SetMarked(true);
  }
  std::string Label(int64 command) const {
    if(command>=0 && command<WorkspaceLayout::ActionButtonCount) return kWorkspaceActions[command].label;
    for(const auto &a:actions) if(a.GetInt64("id",0)==command) return a.GetString("label","");
    return "(Unavailable action)";
  }
  BButton *Button(const char *name,uint32 cmd) {
    auto *button = new BButton(name, name, new BMessage(cmd));
    buttons.push_back(button);
    return button;
  }
  void ReadProperties(NamedToolbar &bar) {
    const std::string title = name->Text();
    if (title.empty() || title.size() > 80) {
      name->MakeFocus(true);
      throw std::runtime_error("Enter a toolbar name of 1 to 80 bytes.");
    }
    bar.name = title;
    bar.dock = ToolbarDock(Pick(docks));
    bar.shown = shown->Value();
  }

  bool EditButtons(NamedToolbar &bar, uint32 cmd) {
    const std::string label = alias->Text();
    if (label.size() > 80)
      throw std::runtime_error("Labels may contain at most 80 bytes.");
    if (cmd == 'tbad') {
      int64 command = Pick(commands);
      if (command < 0)
        throw std::runtime_error("Choose a command before adding a button.");
      if (bar.items.size() >= 64)
        throw std::runtime_error("Maximum 64 buttons per toolbar.");
      if (command >= WorkspaceLayout::ActionButtonCount)
        command = actions.at(command - WorkspaceLayout::ActionButtonCount).GetInt64("id", 0);
      item = bar.items.size();
      bar.items.push_back({Id(), command, label});
      return true;
    }
    if (bar.items.empty()) return false;
    switch (cmd) {
    case 'tblb':
      bar.items[item].label = label;
      break;
    case 'tbdl':
      bar.items.erase(bar.items.begin() + item);
      break;
    case 'tbip': case 'tbin': {
      const int next = std::clamp(item + (cmd == 'tbip' ? -1 : 1), 0, int(bar.items.size()) - 1);
      if (next == item) return false;
      std::swap(bar.items[item], bar.items[next]);
      item = next;
      break;
    }
    default:
      return false;
    }
    return true;
  }

public:
  ToolbarEditor(WorkspaceLayout &l,const std::vector<BMessage> &a)
      : BGroupView("Toolbars",B_VERTICAL),layout(l),actions(a) {
    bars=Field("Toolbar:");items=Field("Button:");commands=Field("Command:");
    docks=Field("Dock:");destination=Field("Move button to:");
    const char *locations[]={"Top","Bottom","Between panels","Left","Right"};
    for(int i=0;i<5;++i) Option(docks,locations[i],i,0);
    name=new BTextControl("toolbar name","Name:","",nullptr);
    alias=new BTextControl("button label","Button label:","",nullptr);
    shown=new BCheckBox("toolbar shown","Visible",nullptr);
    existingActions = new BGroupView(B_VERTICAL, 3);
    BLayoutBuilder::Group<>(existingActions)
      .AddGroup(B_HORIZONTAL,3).Add(Button("New toolbar",'tbne'))
      .Add(Button("Update toolbar",'tbup')).Add(Button("Remove toolbar",'tbrm')).End()
      .AddGroup(B_HORIZONTAL,3).Add(Button("Earlier toolbar",'tbpr')).Add(Button("Later toolbar",'tbnx')).End();
    createActions = new BGroupView(B_HORIZONTAL, 3);
    BLayoutBuilder::Group<>(createActions).Add(Button("Create toolbar", 'tbcr'))
      .Add(Button("Cancel new toolbar", 'tbca')).AddGlue();
    transferActions = new BGroupView(B_HORIZONTAL, 3);
    BLayoutBuilder::Group<>(transferActions).Add(destination).Add(Button("Move to toolbar",'tbmv'));
    BLayoutBuilder::Group<>(this,B_VERTICAL,3).SetInsets(B_USE_WINDOW_SPACING)
      .Add(bars).Add(name)
      .AddGroup(B_HORIZONTAL,3).Add(docks).Add(shown).End()
      .Add(existingActions)
      .Add(items).Add(commands).Add(alias)
      .AddGroup(B_HORIZONTAL,3).Add(Button("Add button",'tbad')).Add(Button("Relabel",'tblb'))
      .Add(Button("Remove button",'tbdl')).End()
      .AddGroup(B_HORIZONTAL,3).Add(Button("Earlier button",'tbip')).Add(Button("Later button",'tbin')).End()
      .Add(transferActions).Add(createActions).AddGlue();
    Reload();
  }

  bool Creating() const { return newBar.has_value(); }

  void Reload() {
    ++revision;
    for (auto *button : buttons)
      button->Message()->SetInt64("toolbarRevision", revision);
    preview = DraftBars();
    selected = std::clamp(selected, 0, std::max(0, int(preview.bars.size()) - 1));
    bars->SetEnabled(!Creating());
    Listi::SetViewVisible(existingActions, !Creating());
    Listi::SetViewVisible(transferActions, !Creating());
    Listi::SetViewVisible(createActions, Creating());
    Clear(bars, Creating() ? "New toolbar" : "No toolbars");
    Clear(destination, "Choose toolbar");
    Clear(items, "No buttons");
    Clear(commands, "Choose command");
    for (size_t i = 0; i < preview.bars.size(); ++i) {
      Option(bars, preview.bars[i].name.c_str(), i, Creating() ? -1 : selected, 'tbsl');
      Option(destination, preview.bars[i].name.c_str(), i, selected);
    }
    const int command = Creating() ? -1 : 0;
    for (int i = 0; i < WorkspaceLayout::ActionButtonCount; ++i)
      Option(commands, kWorkspaceActions[i].description, i, command);
    for (size_t i = 0; i < actions.size(); ++i)
      Option(commands, actions[i].GetString("label", ""), WorkspaceLayout::ActionButtonCount + i, command);
    if (!Creating() && preview.bars.empty()) {
      name->SetText("");
      alias->SetText("");
      return;
    }
    const auto &bar = Creating() ? *newBar : preview.bars[selected];
    if (!Creating()) {
      name->SetText(bar.name.c_str());
      shown->SetValue(bar.shown);
      docks->Menu()->ItemAt(int(bar.dock))->SetMarked(true);
    }
    item = std::clamp(item, 0, std::max(0, int(bar.items.size()) - 1));
    for (size_t i = 0; i < bar.items.size(); ++i) {
      const auto &entry = bar.items[i];
      const auto text = entry.label.empty() ? Label(entry.command) : entry.label;
      Option(items, text.c_str(), i, item, 'tbit');
    }
    alias->SetText(bar.items.empty() ? "" : bar.items[item].label.c_str());
  }

  // Return true only after a change to the outer workspace's toolbar layout.
  bool Change(const BMessage &event) {
    if (event.GetInt64("toolbarRevision", -1) != revision)
      return false;
    const uint32 cmd = event.what;
    const int index = event.GetInt32("index", -1);
    if (cmd == 'tbne') {
      if (!Creating()) {
        if (preview.bars.size() >= 32)
          throw std::runtime_error("Maximum 32 toolbars.");
        newBar = NamedToolbar{Id(), "", ToolbarDock::Top, true, {}};
        previousItem = item;
        item = 0;
        name->SetText("");
        shown->SetValue(B_CONTROL_ON);
        docks->Menu()->ItemAt(int(ToolbarDock::Top))->SetMarked(true);
        Reload();
        name->MakeFocus(true);
      }
      return false;
    }
    if (cmd == 'tbca') {
      if (Creating()) {
        newBar.reset();
        item = previousItem;
        Reload();
      }
      return false;
    }
    if (cmd == 'tbsl' || cmd == 'tbit') {
      if (cmd == 'tbsl') {
        if (Creating()) return false;
        selected = index;
        item = 0;
      } else {
        item = index;
      }
      Reload();
      return false;
    }
    if (Creating() && cmd != 'tbcr') {
      if (EditButtons(*newBar, cmd)) Reload();
      return false;
    }

    auto edited = DraftBars();
    auto &all = edited.bars;
    if (cmd == 'tbcr') {
      if (!Creating()) return false;
      if (all.size() >= 32)
        throw std::runtime_error("Maximum 32 toolbars.");
      ReadProperties(*newBar);
      selected = all.size();
      all.push_back(std::move(*newBar));
      newBar.reset();
    } else {
      if (all.empty())
        throw std::runtime_error("Create a toolbar first.");
      if (!layout.toolbars.customized && cmd != 'tbup' &&
          (all[0].items.size() != preview.bars[0].items.size() ||
           !std::equal(all[0].items.begin(), all[0].items.end(), preview.bars[0].items.begin(),
                       [](const auto &a, const auto &b) { return a.command == b.command; }))) {
        Reload();
        throw std::runtime_error("File actions changed. Select the button again.");
      }
      auto &bar = all[selected];
      switch (cmd) {
      case 'tbup':
        ReadProperties(bar);
        break;
      case 'tbrm':
        all.erase(all.begin() + selected);
        break;
      case 'tbpr': case 'tbnx': {
        const int next = std::clamp(selected + (cmd == 'tbpr' ? -1 : 1), 0, int(all.size()) - 1);
        if (next == selected) return false;
        std::swap(all[selected], all[next]);
        selected = next;
        break;
      }
      case 'tbmv': {
        const int to = Pick(destination);
        if (bar.items.empty() || to < 0 || to == selected) return false;
        if (all[to].items.size() >= 64) throw std::runtime_error("Target toolbar is full.");
        all[to].items.push_back(bar.items[item]);
        bar.items.erase(bar.items.begin() + item);
        selected = to;
        item = all[to].items.size() - 1;
        break;
      }
      default:
        if (!EditButtons(bar, cmd)) return false;
      }
    }
    edited.customized = true;
    layout.toolbars = std::move(edited);
    Reload();
    return true;
  }
};
