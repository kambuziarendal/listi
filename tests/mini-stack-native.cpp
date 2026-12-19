// Test only. Never enumerate or change another application's windows.
#include "FolderPlayer.h"
#include "SpokenLibrary.h"
#include "MusicRecognitionStore.h"
#include "ReadWorker.h"
#include <Application.h>
#include <Autolock.h>
#include <Bitmap.h>
#include <Button.h>
#include <LayoutBuilder.h>
#include <Slider.h>
#include <WindowStack.h>
#include <cstdio>
#define CHECK(x) do { if (!(x)) { printf("FAIL %d: %s\n",__LINE__,#x); return 1; } } while (0)
int main(int argc, char** argv) {
  using namespace Listi;
  CHECK(argc==2);
  BApplication app("application/x-vnd.Listi-MiniProbe");
  struct stat st{};
  CHECK(!lstat(argv[1],&st) && S_ISREG(st.st_mode));
  SpokenPart track{argv[1],MusicFileStamp(st),"Mini test",""};
  auto* w=new BWindow(BRect(10,10,710,340),"Source",B_TITLED_WINDOW,0);
  auto* dock=CreateFolderPlayer();
  BLayoutBuilder::Group<>(w,B_VERTICAL).Add(dock).AddGlue();
  auto cover=std::make_shared<BBitmap>(BRect(0,0,63,63),B_RGB32);
  CHECK(cover->InitCheck()==B_OK);
  memset(cover->Bits(),0x70,cover->BitsLength());
  std::weak_ptr<BBitmap> alive=cover;
  PlayAlbumTracks(dock,{track},0,cover);
  cover.reset();
  w->Show();
  auto press=[](BWindow* win,const char* name){
    BAutolock lock(win);
    auto* b=dynamic_cast<BButton*>(win->FindView(name));
    return b && !b->IsHidden() && b->IsEnabled() && b->Invoke()==B_OK;
  };
  auto pos=[](BWindow* win){
    BAutolock lock(win);
    auto* slider=dynamic_cast<BSlider*>(win->FindView("position"));
    return slider ? slider->Value() : -1;
  };
  for(int i=0; i<250 && pos(w)<15;++i)snooze(40000);
  int first=pos(w);
  CHECK(first>=15 && press(w,"Mini player"));
  BWindow* mini=nullptr;
  for(int i=0;i<150 && !mini;++i) {
    snooze(50000);
    for(int j=0;j<app.CountWindows();++j) {
      auto* candidate=app.WindowAt(j);
      if(candidate && candidate!=w && std::string(candidate->Title())=="Folder player")
        mini=candidate;
    }
  }
  CHECK(mini && !alive.expired());
  snooze(500000);
  {
    BAutolock lock(mini);
    CHECK(mini->Look()==B_TITLED_WINDOW_LOOK && mini->Feel()==B_NORMAL_WINDOW_FEEL);
    CHECK(!(mini->Flags() & (B_NOT_RESIZABLE|B_NOT_H_RESIZABLE|B_NOT_V_RESIZABLE)));
    CHECK(mini->FindView("mini cover") && mini->Frame().Width()<475);
  }
  CHECK(pos(mini)>=first);
  auto* peer=new BWindow(BRect(30,30,575,230),"Probe peer",B_TITLED_WINDOW,0);
  peer->Show();
  {
    snooze(350000);
    auto verify=[&](const char* phase) {
      BAutolock lock(mini);
      BWindowStack stack(mini);
      const int n=stack.CountWindows();
      const bool has=stack.HasWindow(peer);
      printf("%s n=%d self=%d peer=%d size=%.0fx%.0f\n",phase,n,stack.HasWindow(mini),has,
             mini->Frame().Width(),mini->Frame().Height());
      return n==2 && has;
    };
    verify("before");
    {
    BAutolock lock(mini);
    BWindowStack stack(mini);
    CHECK(stack.AddWindow(peer)==B_OK);
    }
    snooze(300000);
    CHECK(verify("stacked"));
    CHECK(press(mini,"Mini player"));
    snooze(900000);
    CHECK(verify("expanded"));
    BAutolock lock(mini);
    BWindowStack stack(mini);
    CHECK(stack.RemoveWindow(peer)==B_OK && !stack.HasWindow(peer));
  }
  CHECK(peer->Lock());peer->Quit();
  const int last=pos(mini);
  CHECK(last>first);
  CHECK(press(mini,"Attach"));
  // The hidden dock can still contain a position newer than the first sample.
  // A queued Attach is not proof that the window thread has handled it.
  bool ready=false;
  for(int i=0;i<100;++i) {
    snooze(50000);
    BAutolock lock(w);
    CHECK(lock.IsLocked());
    auto* slider=dynamic_cast<BSlider*>(w->FindView("position"));
    auto* close=dynamic_cast<BButton*>(w->FindView("Close"));
    CHECK(slider && close);
    ready=!dock->IsHidden() && !close->IsHidden() && close->IsEnabled() && slider->Value()>last;
    if (ready || !i || i==99)
      printf("dock sample=%d hidden=%d closeHidden=%d enabled=%d first=%d last=%d now=%d\n",
        i,dock->IsHidden(),close->IsHidden(),close->IsEnabled(),first,last,slider->Value());
    if (ready) break;
  }
  CHECK(ready);
  CHECK(press(w,"Close"));
  snooze(500000);
  CHECK(w->Lock());
  CHECK(dock->IsHidden(dock) && alive.expired());
  w->Quit();
  CHECK(DrainReadWorkers(5000000));
  puts("PASS mini, shared cover, same window after stacking and expansion, progress and redock");
}
