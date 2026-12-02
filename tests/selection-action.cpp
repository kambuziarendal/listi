// SPDX-License-Identifier: MIT
#include "ApplicationServices.h"
#include "Common.h"
#include "MainWindow.h"
#include "OpenWith.h"
#include "SelectionLibrary.h"
#include "Pane.h"
#include "PanelTools.h"
#include "SavedPlaces.h"
#include "SavedSearches.h"
#include "WorkspaceEditor.h"
#include <Application.h>
#include <Autolock.h>
#include <Button.h>
#include <File.h>
#include <MenuBar.h>
#include <MenuItem.h>
#include <TabView.h>
#include <TextControl.h>
#include <Window.h>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <thread>
#include <unistd.h>

namespace fs = std::filesystem;
static fs::path dir;
static void Check(bool ok, const char *label) {
  if (!ok) { std::cerr << "FAIL " << label << std::endl; std::_Exit(2); }
}
template<class F> static void Wait(const char *label, F f) {
  for (int i = 0; i < 200; ++i) {
    if (f()) return;
    snooze(50000);
  }
  Check(false, label);
}
static std::string Read(const fs::path &p) {
  std::ifstream input(p);
  return {std::istreambuf_iterator<char>(input), {}};
}
class Fixture : public BApplication {
public:
  Fixture() : BApplication("application/x-vnd.Listi-ActionWindowTest") {}
  void MessageReceived(BMessage *m) override {
    if (m->what == kSavePreferences) {
      BFile file((dir/"settings").c_str(), B_WRITE_ONLY|B_CREATE_FILE|B_ERASE_FILE);
      Check(m->Flatten(&file)==B_OK,"save browser settings");
    } else BApplication::MessageReceived(m);
  }
};
static void Edit(BWindow *owner, bool remove) {
  owner->PostMessage(kOpenWorkspaceEditor);
  Wait("workspace editor", [&] {
    for (int i=0; i<be_app->CountWindows(); ++i) {
      auto *win=be_app->WindowAt(i);
      if (!win) continue;
      BAutolock lock(win);
      if (!lock.IsLocked() || std::string(win->Title())!="Customize workspace") continue;
      auto *name=dynamic_cast<BTextControl*>(win->FindView("action name"));
      auto *path=dynamic_cast<BTextControl*>(win->FindView("action path"));
      Check(name && path,"ordinary action fields");
      if (remove) {
        auto *button=dynamic_cast<BButton*>(win->FindView("remove selection action"));
        Check(button && button->Invoke()==B_OK,"remove action");
      } else {
        name->SetText("Send test refs");
        path->SetText((dir/"Receiver").c_str());
      }
      auto *save=dynamic_cast<BButton*>(win->FindView("save workspace"));
      Check(save && save->Invoke()==B_OK,"save action");
      return true;
    }
    return false;
  });
}
static void Exercise(bool restart, bool named) {
  Preferences prefs;
  if (restart || named) {
    BFile file((dir/"settings").c_str(), B_READ_ONLY);
    BMessage saved;
    Check(saved.Unflatten(&file)==B_OK,"preferences from prior process");
    prefs.Load(saved);
  }
  if (named) {
    auto library = SelectionLibrary(prefs.selectionAction);
    Check(library.size() == 1, "legacy primary action restored");
    auto second = Listi::ConfigureSelectionAction("Photo receiver", (dir/"Receiver").string(), {});
    library.push_back(second);
    prefs.selectionAction = SaveSelectionLibrary(library);
    prefs.operationsInWindow = false;
    prefs.toolbars.customized = true;
    prefs.toolbars.bars = {
      {1, "Transfers", ToolbarDock::Between, true, {{2, 2, "Transfer"}}},
      {3, "Foto", ToolbarDock::Top, true, {{4, second.GetInt64("id",0), "Send photos"}}}
    };
  }
  auto *win=CreateMainWindow(prefs,{}, {},false,{},false);
  win->Show();
  if (!restart && !named) Edit(win,false);
  auto actionButton=[&]{return dynamic_cast<BButton*>(win->FindView(named ? "Send photos" : "user selection action"));};
  Wait("configured button visible",[&]{
    BAutolock lock(win);
    return actionButton() && !actionButton()->IsHidden() &&
           std::string(actionButton()->Label())==(named ? "Send photos" : "Send test refs");
  });
  const int side=restart?1:0;
  const auto source=dir/(side?"right":"left");
  const auto other=dir/(side?"left":"right");
  Pane *pane;
  {
    BAutolock lock(win);
    auto &left=dynamic_cast<Listi::PanelTools*>(win->FindView("first panel tools"))->Files();
    auto &right=dynamic_cast<Listi::PanelTools*>(win->FindView("second panel tools"))->Files();
    pane=side?&right:&left;
    left.Navigate((dir/"left").c_str()); right.Navigate((dir/"right").c_str());
  }
  Wait("selected panel ready",[&]{
    BAutolock lock(win);
    return !pane->IsScanning() && pane->LocationValid() && source==pane->Path();
  });
  const auto receipts=dir/"receipt";
  const auto before=Read(receipts);
  std::vector<std::string> ordered;
  {
    BAutolock lock(win);
    pane->FocusList();
    BMessage activate(kActivate); activate.AddInt32("pane",side); win->MessageReceived(&activate);
    pane->Select(0);
    win->MessageReceived(actionButton()->Message());
    Check(pane->MatchPattern("*.txt",true)==2,"selected only the two documents");
    ordered=pane->Selected();
    Check(ordered.size()==2 && ordered[0]!=ordered[1],"distinct visible rows");
    for (const auto &path:ordered) Check(fs::path(path).parent_path()==source,"correct active pane");
    Check(actionButton()->Invoke()==B_OK,"invoke normal button");
  }
  Wait("receiver observed one ordered native refs message",[&]{
    const auto text=Read(receipts);
    const auto suffix="\n"+ordered[0]+"\n"+ordered[1]+"\nend\n";
    if (text.rfind(before+"team ",0)!=0 || text.size()<suffix.size()) return false;
    const auto team=text.substr(before.size()+5,text.size()-suffix.size()-before.size()-5);
    return !team.empty() && team.find_first_not_of("0123456789")==team.npos &&
           text.compare(text.size()-suffix.size(),suffix.size(),suffix)==0;
  });
  if (named) {
    BAutolock lock(win);
    auto *foto=win->FindView("Foto"), *transfers=win->FindView("Transfers");
    auto *left=win->FindView("first panel tools"), *right=win->FindView("second panel tools");
    Check(foto && transfers && left && right && actionButton()->Parent()==foto,
          "actual named toolbar owns the configured button");
    auto frame=[](BView *v){return v->ConvertToScreen(v->Bounds());};
    Check(frame(foto).bottom < frame(left).top && frame(transfers).left > frame(left).right &&
          frame(transfers).right < frame(right).left, "Foto above; Transfers between the two panes");
    auto *copy=dynamic_cast<BButton*>(transfers->FindView("Transfer"));
    Check(copy && copy->IsEnabled() && std::string(copy->Label()).find("→") != std::string::npos,
          "named transfer shows destination direction");
    Check(pane->MatchPattern("transfer-only.bin", true)==1, "select transfer fixture");
    Check(copy->Invoke()==B_OK,"invoke actual named Copy");
  }
  if (named) Wait("only selected bytes reach opposite pane",[&]{
    return Read(dir/"right"/"transfer-only.bin")=="toolbar transfer fixture";
  });
  if (named) {
    Wait("ready to begin one conflicting copy", [&] {
      BAutolock lock(win);
      if (pane->IsScanning()) return false;
      Check(pane->MatchPattern("ignored.bin", true)==1, "select conflict fixture");
      auto *copy=dynamic_cast<BButton*>(win->FindView("Transfer"));
      Check(copy && copy->Invoke()==B_OK,"start conflicting copy");
      return true;
    });
    int64 request = -1;
    auto skipButton=[&]{return dynamic_cast<BButton*>(win->FindView("Skip"));};
    Wait("real copy paused for a decision",[&] {
      BAutolock lock(win);
      auto *skip=skipButton();
      if (!skip || skip->IsHidden() || !skip->Message()) return false;
      request=skip->Message()->GetInt64("request",-1);
      return request>=0;
    });
    win->PostMessage(kOpenWorkspaceEditor);
    Wait("open toolbar draft during pending job",[&] {
      for (int i=0; i<be_app->CountWindows(); ++i) {
        auto *editor=be_app->WindowAt(i);
        if (!editor) continue;
        BAutolock lock(editor);
        if (!lock.IsLocked() || std::string(editor->Title())!="Customize workspace") continue;
        auto *tabs=dynamic_cast<BTabView*>(editor->FindView("workspace tabs"));
        Check(tabs,"toolbar editor tabs");
        tabs->Select(4);
        auto *name=dynamic_cast<BTextControl*>(editor->FindView("toolbar name"));
        auto *update=dynamic_cast<BButton*>(editor->FindView("Update toolbar"));
        auto *save=dynamic_cast<BButton*>(editor->FindView("save workspace"));
        Check(name && update && save,"rename controls");
        name->SetText("Transfers pending");
        Check(update->Invoke()==B_OK && save->Invoke()==B_OK,"apply layout change");
        return true;
      }
      return false;
    });
    Wait("renamed toolbar leaves the same job pending",[&] {
      BAutolock lock(win);
      if (!win->FindView("Transfers pending")) return false;
      auto *skip=skipButton();
      Check(skip && !skip->IsHidden() && skip->Message()->GetInt64("request",-1)==request,
            "original conflict not replaced or answered by layout change");
      Check(skip->Invoke()==B_OK,"skip conflict once");
      return true;
    });
    Wait("single answer releases pending conflict",[&] {
      BAutolock lock(win);
      return skipButton() && skipButton()->IsHidden();
    });
    Check(Read(dir/"right"/"ignored.bin")=="rightignored.bin","original destination retained");
  }
  if (restart) {
    const auto accepted=Read(receipts);
    fs::rename(dir/"Receiver",dir/"Receiver.original");
    {
      BAutolock lock(win);
      win->MessageReceived(actionButton()->Message());
      std::ofstream(dir/"Receiver")<<"not an application";
      win->MessageReceived(actionButton()->Message());
    }
    Edit(win,true);
    Wait("removed from window and menu",[&]{
      BAutolock lock(win);
      auto *menu=dynamic_cast<BMenuBar*>(win->FindView("menu"));
      return actionButton()->IsHidden() && !menu->FindItem(Listi::kSendSelection);
    });
    Check(accepted==Read(receipts),"no launch for missing or replaced application");
  }
  for (auto folder:{source,other})
    for (auto name:{"01 'blå'.txt","02 two words.txt","ignored.bin"})
      Check(Read(folder/name)==folder.filename().string()+name,"original unchanged");
  if (!named) Wait("saved config matches requested state",[&]{
    BFile file((dir/"settings").c_str(), B_READ_ONLY);
    BMessage saved, action;
    return saved.Unflatten(&file)==B_OK && saved.FindMessage("selectionAction",&action)==B_OK &&
           action.HasInt64("id")!=restart;
  });
  { BAutolock lock(win); win->PostMessage(B_QUIT_REQUESTED); }
  be_app->PostMessage(B_QUIT_REQUESTED);
}
int main(int argc,char **argv) {
  Check(argc==3,"usage: selection-action FIXTURE create|restart");
  dir=fs::canonical(argv[1]);
  Fixture app;
  std::thread worker([&]{Exercise(std::string(argv[2])=="restart", std::string(argv[2])=="named");});
  app.Run(); worker.join();
}
