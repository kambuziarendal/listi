// SPDX-License-Identifier: MIT
// Link instead of AlbumPanel.o; use only generated fixture folders.
#include "../src/AlbumPanel.cpp"
#include <Application.h>
#include <fstream>
#include <sstream>
#include <set>

namespace {
constexpr uint32 ping = 'mfp?';
class Probe final : public BWindow {
public:
  Probe(): BWindow(BRect(5,5,745,445),"Media fixture",B_TITLED_WINDOW,0) {}
  void MessageReceived(BMessage* message) override {
    if (message->what==ping) message->SendReply(B_REPLY);
    else BWindow::MessageReceived(message);
  }
};
}

int main(int argc,char** argv) {
  using namespace Listi;
  if (argc!=2) return 2;
  BApplication app("application/x-vnd.Listi-MediaFormatWindow");
  std::string root=std::string(argv[1])+"/";
  std::ifstream cases(root+"cases");
  std::set<std::string> seen;
  int failures=0;
  for (std::string line;std::getline(cases,line);) {
    std::istringstream fields(line);
    std::string file,format,t,c,d;
    std::getline(fields,file,'|'); std::getline(fields,format,'|');
    std::getline(fields,t,'|'); std::getline(fields,c,'|'); std::getline(fields,d);
    if (!seen.insert(file).second || d.empty()) return 2;
    auto folder=root+file.substr(0,file.rfind('/')), name=file.substr(file.rfind('/')+1);
    struct stat st{};
    if (lstat(folder.c_str(),&st) || !S_ISDIR(st.st_mode)) return 2;
    auto* w=new Probe;
    auto* dock=CreateFolderPlayer();
    auto* panel=new AlbumPanel(0,folder,{st.st_dev,st.st_ino},dock);
    BLayoutBuilder::Group<>(w,B_VERTICAL).Add(panel).Add(dock);
    auto* list=dynamic_cast<BListView*>(panel->FindView("album tracks"));
    auto* library=dynamic_cast<BButton*>(panel->FindView("album library"));
    auto* play=dynamic_cast<BButton*>(panel->FindView("album play"));
    auto* cover=panel->FindView("album panel cover");
    auto* artist=dynamic_cast<BStringView*>(panel->FindView("album artist"));
    auto* title=dynamic_cast<BStringView*>(panel->FindView("album title"));
    if (!library || !list || !play || !cover || !artist || !title) return 2;
    BMessenger target(w);
    bigtime_t begin=system_time(), peak=0, loaded=0;
    w->Show();
    bool ok=false;
    int phase=0;
    bigtime_t changed=0;
    BMessage stale;
    while (system_time()-begin<8000000) {
      snooze(40000);
      BMessage query(ping),reply;
      auto now=system_time();
      if (target.SendMessage(&query,&reply,500000,500000)!=B_OK || reply.what!=B_REPLY) { ok=false; break; }
      peak=std::max(peak,system_time()-now);
      if (w->LockWithTimeout(500000)!=B_OK) return 2;
      auto* item=dynamic_cast<BStringItem*>(list->ItemAt(0));
      if (item && list->CountItems()==1 && (library->Value()!=0)==(phase==1)) {
        if (!loaded) loaded=system_time()-begin;
        if (phase!=2) list->Select(0);
        if (phase==1) panel->MessageReceived(&stale);
        const std::string row=item->Text();
        bool tagged=t=="1", supported=format!="-";
        bool meta=tagged ? row.find("7.  Blue")!=row.npos && row.find("Liv")!=row.npos &&
            row.find("North")!=row.npos && std::string(artist->Text())=="Liv" &&
            std::string(title->Text())=="North" : row.find(name)!=row.npos &&
            std::string(artist->Text()).empty();
        bool time=supported ? row.find(d=="120000"?"2:00":"0:02")!=row.npos :
                              row.find(':')==row.npos;
        bool expectedPlay=supported && phase!=1;
        ok=meta && time && play->IsEnabled()==expectedPlay && (!cover->IsHidden())==(c=="1") &&
           dock->IsHidden(dock) && list->CurrentSelection()==0;
        if (ok && phase<2 && system_time()-begin-loaded>300000) {
          if (phase==0) stale=*play->Message();
          if (library->Invoke()!=B_OK) return 2;
          ++phase;
          changed=system_time();
          ok=false;
        }
      }
      w->Unlock();
      if (ok && phase==2 && system_time()-changed>250000) break;
    }
    if (!w->Lock()) return 2;
    w->Quit();
    if (!DrainReadWorkers(5000000)) return 2;
    ok=ok && phase==2 && peak>0 && peak<500000;
    printf("UI %s load_us=%lld ping_us=%lld phase=%d %s\n",name.c_str(),(long long)loaded,
           (long long)peak,phase,ok?"PASS":"FAIL");
    fflush(stdout);
    failures+=!ok;
  }
  if (seen.size()!=18) return 2;
  return failures?1:0;
}
