// SPDX-License-Identifier: MIT
// One synthetic track per process; measure output separately, not via this slider.
#include "../src/AlbumPanel.cpp"
#include <Application.h>
#include <Slider.h>
#include <cstdio>
#include <sys/stat.h>
int main(int argc, char** argv) {
  using namespace Listi;
  if (argc!=2) return 2;
  BApplication app("application/x-vnd.Listi-MediaFormatPlay");
  std::string path=argv[1], folder=path.substr(0,path.rfind('/'));
  struct stat st{};
  if (lstat(folder.c_str(),&st) || !S_ISDIR(st.st_mode) || IsPanelFileOnly(path)) return 2;
  auto* w=new BWindow(BRect(5,5,745,445),"Synthetic audio",B_TITLED_WINDOW,0);
  auto* dock=CreateFolderPlayer();
  auto* panel=new AlbumPanel(0,folder,{st.st_dev,st.st_ino},dock);
  BLayoutBuilder::Group<>(w,B_VERTICAL).Add(panel).Add(dock);
  auto* list=dynamic_cast<BListView*>(panel->FindView("album tracks"));
  auto* play=dynamic_cast<BButton*>(panel->FindView("album play"));
  if (!list || !play) return 2;
  w->Show();
  bool clicked=false, current=false;
  int peak=0;
  bigtime_t clickAt=0;
  auto begin=system_time();
  for (;;) {
    snooze(50000);
    if (w->LockWithTimeout(1000000)!=B_OK) return 2;
    if (!clicked && list->CountItems()==1) {
      list->Select(0);
      if (play->IsEnabled()) {
        clicked=play->Invoke()==B_OK;
        clickAt=system_time();
      }
    }
    SpokenPart p;
    if (clicked && CurrentFolderTrack(dock,p) && p.path==path) {
      current=true;
      auto* slider=dynamic_cast<BSlider*>(dock->FindView("position"));
      if (slider) peak=std::max(peak,int(slider->Value()));
    }
    const bool done=system_time()-begin>8500000 ||
      (clicked && system_time()-clickAt>4500000);
    if (done) {
      StopFolderPlayback(dock);
      w->Quit();
      break;
    }
    w->Unlock();
  }
  const bool drained=DrainReadWorkers(5000000);
  printf("PLAY clicked=%d selected=%d peak=%d drained=%d\n",clicked,current,peak,drained);
  return clicked && current && drained && peak>0 ? 0:1;
}
