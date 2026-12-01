// SPDX-License-Identifier: MIT
#pragma once
#include "WorkspaceActions.h"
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
  static void Clear(BMenuField *f) {
    while(auto *i=f->Menu()->RemoveItem(int32(0))) delete i;
  }
  static void Option(BMenuField *f,const char *label,int index,int active,uint32 command=0) {
    auto message=new BMessage(command); message->AddInt32("index",index);
    auto entry=new BMenuItem(label,message); f->Menu()->AddItem(entry);
    if(index==active) entry->SetMarked(true);
  }
  std::string Label(int64 command) const {
    if(command>=0 && command<WorkspaceLayout::ActionButtonCount) return kWorkspaceActions[command].label;
    for(const auto &a:actions) if(a.GetInt64("id",0)==command) return a.GetString("label","");
    return "(Unavailable action)";
  }
  static BButton *Button(const char *name,uint32 cmd) {
    return new BButton(name,name,new BMessage(cmd));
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
    BLayoutBuilder::Group<>(this,B_VERTICAL,3).SetInsets(B_USE_WINDOW_SPACING)
      .Add(bars).Add(name)
      .AddGroup(B_HORIZONTAL,3).Add(docks).Add(shown).Add(Button("New toolbar",'tbne'))
      .Add(Button("Update toolbar",'tbup')).Add(Button("Remove toolbar",'tbrm')).End()
      .AddGroup(B_HORIZONTAL,3).Add(Button("Earlier toolbar",'tbpr')).Add(Button("Later toolbar",'tbnx')).End()
      .Add(items).Add(commands).Add(alias)
      .AddGroup(B_HORIZONTAL,3).Add(Button("Add button",'tbad')).Add(Button("Relabel",'tblb'))
      .Add(Button("Remove button",'tbdl')).End()
      .AddGroup(B_HORIZONTAL,3).Add(Button("Earlier button",'tbip')).Add(Button("Later button",'tbin')).End()
      .AddGroup(B_HORIZONTAL,3).Add(destination).Add(Button("Move to toolbar",'tbmv')).End().AddGlue();
    Reload();
  }

  void Reload() {
    preview = DraftBars();
    selected=std::clamp(selected,0,std::max(0,int(preview.bars.size())-1));
    Clear(bars);Clear(destination);Clear(items);Clear(commands);
    for(size_t i=0;i<preview.bars.size();++i) {
      Option(bars,preview.bars[i].name.c_str(),i,selected,'tbsl');
      Option(destination,preview.bars[i].name.c_str(),i,selected);
    }
    for(int i=0;i<WorkspaceLayout::ActionButtonCount;++i)
      Option(commands,kWorkspaceActions[i].description,i,0);
    for(size_t i=0;i<actions.size();++i)
      Option(commands,actions[i].GetString("label",""),WorkspaceLayout::ActionButtonCount+i,0);
    if(preview.bars.empty()){name->SetText("");alias->SetText("");return;}
    const auto &bar=preview.bars[selected];
    name->SetText(bar.name.c_str());shown->SetValue(bar.shown);
    docks->Menu()->ItemAt(int(bar.dock))->SetMarked(true);
    item=std::clamp(item,0,std::max(0,int(bar.items.size())-1));
    for(size_t i=0;i<bar.items.size();++i) {
      const auto &x=bar.items[i];auto text=x.label.empty()?Label(x.command):x.label;
      Option(items,text.c_str(),i,item,'tbit');
    }
    alias->SetText(bar.items.empty()?"":bar.items[item].label.c_str());
  }

  void Change(uint32 cmd,int index) {
    if(cmd=='tbsl'||cmd=='tbit') {
      if(cmd=='tbsl'){selected=index;item=0;} else item=index;
      Reload();return;
    }
    std::string title=name->Text(),label=alias->Text();
    if(title.size()>80||label.size()>80) throw std::runtime_error("Labels may contain at most 80 bytes.");
    auto edited = DraftBars();
    if (!layout.toolbars.customized && cmd != 'tbne' && cmd != 'tbup' &&
        (edited.bars[0].items.size() != preview.bars[0].items.size() ||
         !std::equal(edited.bars[0].items.begin(), edited.bars[0].items.end(),
                     preview.bars[0].items.begin(),
                     [](const auto &a, const auto &b){ return a.command == b.command; }))) {
      Reload();
      throw std::runtime_error("File actions changed. Select the button again.");
    }
    edited.customized=true;
    auto &all=edited.bars;
    if(cmd=='tbne'){
      if(title.empty()||all.size()>=32) throw std::runtime_error("Enter a name; maximum 32 toolbars.");
      selected=all.size();all.push_back({Id(),title,ToolbarDock(Pick(docks)),bool(shown->Value()),{}});item=0;
    }else{
      if(all.empty()) throw std::runtime_error("Create a toolbar first.");
      auto &bar=all[selected];
      if(cmd=='tbup'){
        if(title.empty()) throw std::runtime_error("Enter a toolbar name.");
        bar.name=title;bar.dock=ToolbarDock(Pick(docks));bar.shown=shown->Value();
      }else if(cmd=='tbrm') all.erase(all.begin()+selected);
      else if(cmd=='tbpr'||cmd=='tbnx'){
        int next=std::clamp(selected+(cmd=='tbpr'?-1:1),0,int(all.size())-1);
        std::swap(all[selected],all[next]);selected=next;
      }else if(cmd=='tbad'){
        if(bar.items.size()>=64) throw std::runtime_error("Maximum 64 buttons per toolbar.");
        int64 c=Pick(commands);
        if(c<0)return;
        if(c>=WorkspaceLayout::ActionButtonCount)c=actions.at(c-WorkspaceLayout::ActionButtonCount).GetInt64("id",0);
        item=bar.items.size();bar.items.push_back({Id(),c,label});
      }else{
        if(bar.items.empty())return;
        if(cmd=='tblb')bar.items[item].label=label;
        else if(cmd=='tbdl')bar.items.erase(bar.items.begin()+item);
        else if(cmd=='tbmv'){
          int to=Pick(destination);
          if(to<0||to==selected)return;
          if(all[to].items.size()>=64)throw std::runtime_error("Target toolbar is full.");
          all[to].items.push_back(bar.items[item]);bar.items.erase(bar.items.begin()+item);
          selected=to;item=all[to].items.size()-1;
        }else{
          int next=std::clamp(item+(cmd=='tbip'?-1:1),0,int(bar.items.size())-1);
          std::swap(bar.items[item],bar.items[next]);item=next;
        }
      }
    }
    layout.toolbars=std::move(edited);Reload();
  }
};
