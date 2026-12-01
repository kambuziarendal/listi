// SPDX-License-Identifier: MIT
#include "ApplicationServices.h"
#include "Common.h"
#include "MainWindow.h"
#include "OpenWith.h"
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
static void Exercise(bool restart) {
  Preferences prefs;
  if (restart) {
    BFile file((dir/"settings").c_str(), B_READ_ONLY);
    BMessage saved;
    Check(saved.Unflatten(&file)==B_OK,"preferences from prior process");
    prefs.Load(saved);
  }
  auto *win=CreateMainWindow(prefs,{}, {},false,{},false);
  win->Show();
  if (!restart) Edit(win,false);
  auto actionButton=[&]{return dynamic_cast<BButton*>(win->FindView("user selection action"));};
  Wait("configured button visible",[&]{
    BAutolock lock(win);
    return actionButton() && !actionButton()->IsHidden() &&
           std::string(actionButton()->Label())=="Send test refs";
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
  Wait("saved config matches requested state",[&]{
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
  std::thread worker([&]{Exercise(std::string(argv[2])=="restart");});
  app.Run(); worker.join();
}
