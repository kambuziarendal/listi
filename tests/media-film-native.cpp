// SPDX-License-Identifier: MIT
// Link without FilmBrowser.o: exercise the same private view/worker implementation.
#include "../src/FilmBrowser.cpp"
#include "../src/Subtitles.h"
#include <Application.h>
#include <SplitView.h>
#include <cmath>
using namespace Listi;
#define CHECK(x) do { if (!(x)) { printf("FAIL %d: %s\n", __LINE__, #x); fflush(stdout); return 1; } } while(0)
int main(int argc, char **argv) {
  CHECK(argc == 2);
  BApplication app("application/x-vnd.ListiFilmTest8256");
  auto window = new BWindow(BRect(5,5,765,430), "Film test", B_TITLED_WINDOW, 0);
  auto list = new FilmList;
  auto tree = new MediaTree(window, new BScrollView("scroll", list, 0, false, true));
  auto split = dynamic_cast<BSplitView *>(tree->ChildAt(1));
  CHECK(split);
  BMessage settings;
  settings.SetFloat("media:tree:share", .68f);
  tree->Restore(settings);
  BLayoutBuilder::Group<>(window, B_VERTICAL).Add(tree);
  list->path = argv[1];
  tree->ShowPath(list->path);
  list->Reset();
  window->Show();
  auto wait = [&] {
    for (int i=0; i<600; ++i) {
      snooze(50000);
      if (!window->Lock()) return false;
      if (list->Complete()) return true;
      window->Unlock();
    }
    return false;
  };
  CHECK(wait());
  auto share = [&] {return split->ItemWeight(0)/(split->ItemWeight(0)+split->ItemWeight(1));};
  printf("width %f share %f\n", tree->Bounds().Width(), share());
  CHECK(!split->IsItemCollapsed(0) && fabs(share()-.68f)<.04);
  settings.SetFloat("media:tree:share", .43f);
  tree->Restore(settings);
  CHECK(fabs(share()-.43f)<.04);
  auto resize = [&](float width) {
    window->ResizeTo(width, 400);
    window->Unlock();
    snooze(600000);
    if (!window->Lock()) return false;
    printf("requested %.1f window %.1f actual %.1f collapsible %d collapsed %d share %.3f\n",
      width, window->Bounds().Width(), tree->Bounds().Width(), split->IsCollapsible(0),
      split->IsItemCollapsed(0), share());
    return fabs(tree->Bounds().Width()-width)<2;
  };
  CHECK(resize(180));
  if (!split->IsItemCollapsed(0)) {
    split->SetCollapsible(0,true);
    split->SetItemCollapsed(0,true);
    printf("FAIL narrow; after enabling collapse: %d\n",split->IsItemCollapsed(0));
    return 1;
  }
  CHECK(split->IsItemCollapsed(0));
  CHECK(resize(740));
  CHECK(!split->IsItemCollapsed(0) && fabs(share()-.43f)<.04);
  BMessage saved;
  tree->Save(saved);
  CHECK(fabs(saved.GetFloat("media:tree:share",0)-.43f)<.04);
  puts("PASS tree restore before and after attachment, narrow and return");
  auto find = [&](const char *name) -> FilmItem * {
    for (int i=0;i<list->CountItems();++i) {
      auto item = dynamic_cast<FilmItem *>(list->ItemAt(i));
      if (item && item->entry.name==name) return item;
    }
    return nullptr;
  };
  for (int i=0;i<3;++i) {
    printf("projection %d count %d\n",i,list->CountItems());
    CHECK(find("sub") && find("colors.mkv") && find("colors.mkv")->image);
    CHECK(bool(find("colors.srt")) == (i==1));
    CHECK(bool(find("ToneA.wav")) == (i==1));
    CHECK(!MatchingSrt(find("colors.mkv")->entry.path).empty());
    if (i==2) break;
    BMessage old(ready);
    old.AddInt64("serial",list->InvocationMessage()->GetInt64("serial",-1));
    old.AddBool("dir",true);
    list->Toggle();
    list->MessageReceived(&old);
    CHECK(list->CountItems()==0);
    window->Unlock();
    CHECK(wait());
  }
  puts("PASS film thumbnails, toggle, stale reply, SRT");
  window->Quit();
  CHECK(DrainReadWorkers(5000000));
  return 0;
}
