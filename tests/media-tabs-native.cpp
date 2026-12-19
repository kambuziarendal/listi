// SPDX-License-Identifier: MIT
// Build instead of AlbumPanel.o, with listi_media available. Pass the absolute
// private Samples directory with two audio files and colors.mkv. For the
// Cedar fixture require sibling Birch (two audio files, no sidecar).
#include "../src/AlbumArtwork.h"
#include <Bitmap.h>
#include <OS.h>
#include <atomic>
#include <filesystem>

namespace Listi {
namespace {
// Delay a real, already decoded result, not the UI or the directory scan.
// No panel pointer crosses threads. Bound the delay even on a failed CHECK.
std::atomic<bool> holdCedar{false}, delayExpired{false};
std::atomic<thread_id> delayedReader{-1}, emptyReader{-1};
std::unique_ptr<BBitmap> ProbeSpokenCover(const std::string& path,
    const std::string& stamp, const TransferControl& control) {
  auto image = ReadSpokenCover(path, stamp, control);
  const auto folder = std::filesystem::path(path).parent_path().filename();
  if (folder == "Birch" && !image) emptyReader = find_thread(nullptr);
  if (folder == "Cedar" && image && holdCedar) {
    delayedReader = find_thread(nullptr);
    const auto deadline = system_time() + 30000000;
    while (holdCedar && system_time() < deadline) snooze(10000);
    if (holdCedar) delayExpired = true;
  }
  return image;
}
}
}
// Only SpokenPanel's call site in this test translation unit is intercepted.
#define ReadSpokenCover ProbeSpokenCover
#include "../src/SpokenPanel.h"
#undef ReadSpokenCover
#include "../src/AlbumPanel.cpp"
#include "../src/MediaFolderKind.h"
#include <Application.h>
#include <SplitView.h>
#include <cmath>
#include <cstdio>

#define CHECK(x) do { if (!(x)) { printf("FAIL %d: %s\n", __LINE__, #x); return 1; } } while (0)

// Snapshot under the same window lock as the assertion. A populated list
// does not prove that the tree is active or has received its final width.
struct MediaTreeProbe {
  static bool Matches(MediaTree& tree, bool active, bool fits) {
    const bool available = active && fits;
    return tree.active == active && tree.state.enabled
        && tree.toggle->IsHidden(tree.toggle) == !active
        && tree.toggle->IsEnabled() == available && tree.state.shown == available
        && tree.split->IsItemCollapsed(0) == !available;
  }

  static void Report(Listi::AlbumPanel& panel, BView* view, BButton* button) {
    auto& tree = *panel.tree;
    const float width = tree.Bounds().Width();
    const float body = tree.body->MinSize().width;
    const float divider = tree.split->SplitterSize();
    const bool fits = tree.state.Fits(width, std::max(160.0f, body), divider);
    printf("TREE tab=%u online=%d library=%d active=%d intent=%d shown=%d collapsed=%d "
           "window=%.1f panel=%.1f details=%.1f width=%.1f bodyMin=%.1f divider=%.1f fits=%d "
           "view=%d button=%d hidden=%d selfHidden=%d enabled=%d\n",
           panel.tabs.Current(), panel.tabs.Online(), panel.tabs.Library(), tree.active,
           tree.state.enabled, tree.state.shown, tree.split->IsItemCollapsed(0),
           panel.Window()->Bounds().Width(), panel.Bounds().Width(),
           panel.details->IsHidden() ? 0.0f : panel.details->Bounds().Width(),
           width, body, divider, fits, view != nullptr, button != nullptr,
           button ? int(button->IsHidden()) : -1, button ? int(button->IsHidden(button)) : -1,
           button ? int(button->IsEnabled()) : -1);
    fflush(stdout);
  }
};

int main(int argc, char** argv) {
  using namespace Listi;
  CHECK((argc==2 || argc==3) && argv[1][0] == '/');
  BApplication app("application/x-vnd.Listi-MediaTabs-Test");
  struct stat st{};
  CHECK(!lstat(argv[1], &st) && S_ISDIR(st.st_mode));
  // The fixture contains one movie and two audio files (with or without art).
  int musicFiles = 0, movies = 0;
  for (const auto& entry : std::filesystem::directory_iterator(argv[1])) {
    const auto path = entry.path();
    if (path.extension() != ".mp3" && path.extension() != ".flac" &&
        path.extension() != ".wav" && path.filename() != "colors.mkv")
      continue;
    struct stat file{};
    CHECK(!lstat(path.c_str(), &file));
    const bool movie = path.filename() == "colors.mkv";
    CHECK(ClassifyLocalMediaFile(path.string(), file) ==
          (movie ? LocalMediaKind::Video : LocalMediaKind::Audio));
    printf("PASS %s: %s\n", movie ? "video" : "audio", path.filename().c_str());
    if (movie) ++movies;
    else ++musicFiles;
  }
  CHECK(musicFiles == 2 && movies == 1);
  auto* window = new BWindow(BRect(5,5,745,445), "Media tabs", B_TITLED_WINDOW, 0);
  auto* dock = CreateFolderPlayer();
  auto* panel = new AlbumPanel(0, argv[1], {st.st_dev,st.st_ino}, dock);
  BLayoutBuilder::Group<>(window, B_VERTICAL).Add(panel).Add(dock);
  auto* list = dynamic_cast<BListView*>(panel->FindView("album tracks"));
  auto* start = dynamic_cast<BButton*>(panel->FindView("album play"));
  auto* strip = dynamic_cast<BGroupView*>(panel->FindView("media tabs"));
  auto* sortButton = dynamic_cast<BButton*>(panel->FindView("album sort"));
  BButton* tabs[4]{};
  int i=0;
  for (auto name : {"tab music","tab books","tab podcasts","tab film"}) {
    tabs[i] = dynamic_cast<BButton*>(panel->FindView(name));
    CHECK(tabs[i++]);
  }
  CHECK(list && start && strip && sortButton);
  window->Show();
  auto wait = [&](int tab, int count) {
    for (int retry=0; retry<400; ++retry) {
      snooze(50000);
      if (!window->Lock()) return false;
      if (tabs[tab]->Value() && list->CountItems()==count) return true;
      window->Unlock();
    }
    return false;
  };
  CHECK(wait(0,2));
  auto* toggleView = panel->FindView("media tree toggle");
  auto* tree = dynamic_cast<BButton*>(toggleView);
  auto reportTree = [&] { MediaTreeProbe::Report(*panel, toggleView, tree); };
  reportTree();
  CHECK(toggleView);
  CHECK(tree);
  CHECK(!tree->IsHidden());
  CHECK(tree->IsEnabled());
  auto* exitMode=dynamic_cast<BButton*>(panel->FindView("close album"));
  CHECK(exitMode && !exitMode->IsHidden() && exitMode->Message()->what==kClosePanelPage);
  CHECK(exitMode->Message()->GetInt32("pane",-1)==0 && exitMode->Message()->HasMessenger("closingView"));
  list->Select(1);
  CHECK(start->IsEnabled());
  BMessage stalePlay(*start->Message()), staleSort(*sortButton->Message());
  auto* artists=dynamic_cast<BListView*>(panel->FindView("music artists"));
  auto* albums=dynamic_cast<BListView*>(panel->FindView("music albums"));
  CHECK(artists && albums && !artists->IsHidden() && !albums->IsHidden());
  CHECK(artists->CountItems()>=2 && albums->CountItems()>=2);
  artists->Select(1);
  CHECK(albums->CurrentSelection()==0 && albums->CountItems()>=2);
  albums->Select(1);
  CHECK(list->CountItems()>=1);
  panel->MessageReceived(&stalePlay);
  CHECK(dock->IsHidden(dock));
  artists->DeselectAll();
  CHECK(artists->CurrentSelection()==0 && albums->CurrentSelection()==0 && list->CountItems()==2);
  list->Select(1);
  auto switchTo = [&](int tab, int count) {
    if (tabs[tab]->Invoke()!=B_OK) return false;
    window->Unlock();
    return wait(tab,count);
  };
  auto* books=dynamic_cast<BListView*>(panel->FindView("audiobook titles"));
  auto* shows=dynamic_cast<BListView*>(panel->FindView("podcast series"));
  CHECK(books && shows && books->IsHidden() && shows->IsHidden());
  auto source=std::filesystem::path(argv[1]);
  if (!source.has_filename()) source=source.parent_path();
  const bool requireCover=std::filesystem::is_regular_file(source/"cover.png");
  const bool paired=source.filename()=="Cedar";
  const auto birch=source.parent_path()/"Birch";
  if (paired) {
    struct stat other{};
    CHECK(requireCover && !lstat(birch.c_str(),&other) && S_ISDIR(other.st_mode));
    CHECK(other.st_dev==st.st_dev && other.st_ino!=st.st_ino);
  }
  auto checkCover=[&](const char* name) {
    auto* view=panel->FindView(name);
    if (!view) return false;
    if (!requireCover) return source.filename()!="Birch" || view->IsHidden(view);
    for (int n=0;n<200 && view->IsHidden();++n) {
      window->Unlock();
      snooze(50000);
      if (!window->Lock()) return false;
    }
    return !view->IsHidden();
  };
  auto checkFolderChange=[&](int tab, const char* name) {
    if (!paired) return true;
    struct ReleaseReader { ~ReleaseReader() { holdCedar=false; } } release;
    auto* view=panel->FindView(name);
    auto* status=dynamic_cast<BStringView*>(panel->FindView("album status"));
    if (!status || !view || view->IsHidden()) return false;
    auto navigate=[&](const std::filesystem::path& folder) {
      const auto epoch=sortButton->Message()->GetInt64("tabRevision",-1);
      BMessage move(kNavigate);
      move.AddBool("tree",true);
      move.AddInt64("treeEpoch",epoch);
      move.AddString("path",folder.c_str());
      panel->MessageReceived(&move);
      return epoch>=0 && sortButton->Message()->GetInt64("tabRevision",-1)>epoch
          && list->CountItems()==0 && view->IsHidden(view);
    };
    auto exited=[](thread_id id) {
      thread_info info{};
      return id>=0 && get_thread_info(id,&info)==B_BAD_THREAD_ID;
    };
    auto loaded=[&](const std::filesystem::path& folder) {
      return list->CountItems()==2 && "2  ·  "+DisplayPathBytes(folder.string())==status->Text();
    };
    auto waitHidden=[&](const std::filesystem::path& folder, auto ready) {
      for (int n=0;n<400;++n) {
        window->Unlock();
        snooze(50000);
        if (!window->Lock()) return false;
        panel->Pulse();
        if (!tabs[tab]->Value() || !view->IsHidden(view) || delayExpired) return false;
        if (loaded(folder) && ready())
          return true;
      }
      return false;
    };
    // First clear a displayed image. Then retire a still-pending Cedar
    // reader and let it return only after Birch's empty job has finished.
    for (bool late : {false,true}) {
      if (late) {
        delayedReader=-1;
        holdCedar=true;
        if (!navigate(source) || !waitHidden(source,[]{return delayedReader>=0;})) return false;
      }
      emptyReader=-1;
      if (!navigate(birch) || !waitHidden(birch,[&]{return exited(emptyReader);})) return false;
      if (late) {
        holdCedar=false;
        if (!waitHidden(birch,[&]{return exited(delayedReader);})) return false;
        panel->Pulse();
        if (!view->IsHidden(view) || delayExpired) return false;
      }
    }
    if (!navigate(source)) return false;
    window->Unlock();
    if (!wait(tab,2) || !loaded(source) || !checkCover(name)) return false;
    printf("PASS %s: Cedar to Birch, late result rejected, Cedar restored\n",name);
    return true;
  };
  CHECK(switchTo(1,2));
  CHECK(!tree->IsHidden());
  CHECK(artists->IsHidden() && albums->IsHidden());
  CHECK(!books->IsHidden() && shows->IsHidden() && books->CountItems()>=2);
  books->Select(1);
  CHECK(list->CountItems()>=1 && checkCover("audiobook cover"));
  CHECK(checkFolderChange(1,"audiobook cover"));
  books->Select(0);
  CHECK(list->CountItems()==2);
  list->Select(0);
  CHECK(switchTo(2,2));
  CHECK(!tree->IsHidden());
  CHECK(books->IsHidden() && !shows->IsHidden() && shows->CountItems()>=2);
  shows->Select(1);
  CHECK(list->CountItems()>=1 && checkCover("podcast cover"));
  CHECK(checkFolderChange(2,"podcast cover"));
  CHECK(switchTo(3,1) && shows->IsHidden() && books->IsHidden());
  auto* video = dynamic_cast<BStringItem*>(list->ItemAt(0));
  CHECK(video && strstr(video->Text(),"colors.mkv"));
  auto* filmTrack=dynamic_cast<FilmTrack*>(video);
  CHECK(filmTrack);
  reportTree();
  CHECK(!tree->IsHidden());
  CHECK(tree->IsEnabled());
  for (int n=0; n<200 && !filmTrack->image; ++n) {
    window->Unlock();
    snooze(50000);
    CHECK(window->Lock());
    CHECK(list->ItemAt(0)==filmTrack);
  }
  CHECK(filmTrack->image);
  auto* entries=dynamic_cast<Tracks*>(list);
  CHECK(entries && entries->toggleFiles);
  entries->toggleFiles();
  CHECK(list->CountItems()>=3);
  entries->toggleFiles();
  CHECK(list->CountItems()==1);
  list->Select(0);
  const std::string order = sortButton->Label();
  panel->MessageReceived(&staleSort);
  panel->MessageReceived(&stalePlay);
  CHECK(sortButton->Label()==order && dock->IsHidden(dock));
  CHECK(switchTo(1,2) && list->CurrentSelection()==0);
  CHECK(!tree->IsHidden());
  CHECK(switchTo(0,2) && list->CurrentSelection()==1);
  panel->MessageReceived(&stalePlay);
  CHECK(dock->IsHidden(dock));
  auto resize = [&](float width, orientation axis) {
    window->ResizeTo(width,440);
    window->Unlock();
    snooze(600000);
    if (!window->Lock()) return false;
    printf("requested %.1f window %.1f panel %.1f min %.1f strip %.1f axis %d expected %d enabled %d hidden %d selection %d\n",width,window->Bounds().Width(),panel->Bounds().Width(),panel->MinSize().width,strip->Bounds().Width(),int(strip->GroupLayout()->Orientation()),int(axis),start->IsEnabled(),start->IsHidden(),int(list->CurrentSelection()));
    for(auto* b:tabs) printf("button %s width %.1f min %.1f hidden %d\n",b->Name(),b->Bounds().Width(),b->MinSize().width,b->IsHidden());
    auto* controls = dynamic_cast<BGroupView*>(panel->FindView("album controls"));
    auto* search = panel->FindView("album search");
    if (!controls || !search || controls->GroupLayout()->Orientation()!=axis) return false;
    for (BView* item : {search,static_cast<BView*>(sortButton),static_cast<BView*>(start)}) {
      BRect frame = item->ConvertToScreen(item->Bounds());
      if (item->IsHidden() || frame.Width()+1 < item->MinSize().width ||
          !panel->ConvertToScreen(panel->Bounds()).Contains(frame)) return false;
    }
    if (std::fabs(panel->Bounds().Width()-width)>2 || strip->GroupLayout()->Orientation()!=axis)
      return false;
    for (auto* button : tabs)
      if (button->IsHidden() || button->Bounds().Width()+1 < button->MinSize().width) return false;
    for (auto* column : {artists,albums}) {
      if (column->IsHidden() || column->Bounds().Width()<20 || column->Bounds().Height()<14 ||
          !panel->ConvertToScreen(panel->Bounds()).Contains(column->ConvertToScreen(column->Bounds())))
        return false;
    }
    return start->IsEnabled() && !start->IsHidden() && list->CurrentSelection()==1;
  };
  CHECK(resize(235,B_VERTICAL));
  reportTree();
  CHECK(!tree->IsEnabled());
  CHECK(!exitMode->IsHidden() && !strcmp(exitMode->Label(),"←"));
  CHECK(panel->ConvertToScreen(panel->Bounds()).Contains(exitMode->ConvertToScreen(exitMode->Bounds())));
  // Optional persistence test: only a fresh, explicitly wrapped private profile.
  if (argc==3) {
    CHECK(!strcmp(argv[2],"--private-lists"));
    const char* cwd=getenv("PWD");
    CHECK(cwd && cwd[0]=='/');
    std::string privateDir=std::string(cwd)+"/private";
    std::string store=privateDir+"/Listi_media_lists_v1.sqlite3";
    struct stat profile{};
    CHECK(!lstat(privateDir.c_str(),&profile) && S_ISDIR(profile.st_mode));
    CHECK(store==SettingsPath("Listi_media_lists_v1.sqlite3").String());
    CHECK(lstat(store.c_str(),&profile)!=0 && errno==ENOENT);
    auto* browse=dynamic_cast<BButton*>(panel->FindView("album library"));
    auto* save=dynamic_cast<BButton*>(panel->FindView("save list"));
    auto* saved=dynamic_cast<BButton*>(panel->FindView("saved lists"));
    auto* status=dynamic_cast<BStringView*>(panel->FindView("album status"));
    CHECK(browse && save && saved && status);
    auto invoke=[&](BButton* button) {
      BMessage click(*button->Message());
      panel->MessageReceived(&click);
    };
    auto waitFor=[&](auto ready) {
      for(int n=0;n<160;++n) {
        window->Unlock();
        snooze(50000);
        if (!window->Lock()) return false;
        if (ready()) return true;
      }
      return false;
    };
    invoke(browse);
    CHECK(waitFor([&]{return !save->IsHidden() && save->IsEnabled();}));
    for (auto* button:{save,saved})
      CHECK(panel->ConvertToScreen(panel->Bounds()).Contains(button->ConvertToScreen(button->Bounds())));
    BMessage oldSave(*save->Message());
    invoke(save);
    CHECK(waitFor([&]{return saved->IsEnabled() && !strcmp(status->Text(),"List saved");}));
    invoke(saved);
    CHECK(waitFor([&]{return !strcmp(saved->Label(),"Current") && list->CountItems()==2;}));
    list->Select(0);
    panel->MessageReceived(&oldSave);
    panel->MessageReceived(&stalePlay);
    CHECK(!save->IsEnabled() && !start->IsEnabled() && dock->IsHidden(dock));
    invoke(saved);
    invoke(browse);
    CHECK(list->CurrentSelection()==1 && start->IsEnabled());
    puts("PASS private save, saved rows at 235, stale Play, return");
  }
  CHECK(resize(740,B_HORIZONTAL));
  reportTree();
  CHECK(!tree->IsHidden());
  CHECK(tree->IsEnabled());
  BMessage offline(B_NODE_MONITOR);
  offline.AddInt32("opcode",B_DEVICE_UNMOUNTED);
  offline.AddInt32("device",st.st_dev+1);
  panel->MessageReceived(&offline);
  CHECK(start->IsEnabled());
  BMessage pending(*start->Message());
  offline.ReplaceInt32("device",st.st_dev);
  panel->MessageReceived(&offline);
  panel->MessageReceived(&pending);
  reportTree();
  CHECK(tree->IsHidden());
  CHECK(!start->IsEnabled() && dock->IsHidden(dock) && list->CurrentSelection()==1);
  auto* library=dynamic_cast<BButton*>(panel->FindView("album library"));
  CHECK(library && library->IsEnabled());
  BMessage oldLibrary(*library->Message());
  panel->MessageReceived(&oldLibrary);
  CHECK(library->Value() && list->CountItems()==2);
  list->Select(0);
  CHECK(!start->IsEnabled());
  panel->MessageReceived(&oldLibrary);
  CHECK(library->Value());
  BMessage back(*library->Message());
  panel->MessageReceived(&back);
  CHECK(!library->Value() && !start->IsEnabled() && list->CurrentSelection()==1);
  CHECK(switchTo(3,1) && !start->IsEnabled() && list->CurrentSelection()==0);
  window->Quit();
  CHECK(DrainReadWorkers(5000000));

  // Keep the window locked and its looper stopped: no queued resize can
  // repair the first layout or overwrite a later one between checks.
  auto* host = new BWindow(BRect(5,5,745,445), "Tree layout", B_TITLED_WINDOW, 0);
  auto* page = new MediaTree(host, new BView("body", B_SUPPORTS_LAYOUT));
  page->SetActive(false);
  host->AddChild(page);
  page->SetActive(true);
  auto layout = [&](float width, bool active, bool fits) {
    page->ResizeTo(width, 400);
    page->Layout(false);
    return page->Bounds().Width() == width && MediaTreeProbe::Matches(*page, active, fits);
  };
  CHECK(layout(732, true, true));
  CHECK(layout(227, true, false));
  CHECK(layout(732, true, true));
  page->SetActive(false);
  CHECK(MediaTreeProbe::Matches(*page, false, true));
  CHECK(layout(227, false, false));
  CHECK(layout(732, false, true));
  page->SetActive(true);
  CHECK(MediaTreeProbe::Matches(*page, true, true));
  host->Quit();
  CHECK(DrainReadWorkers(5000000));
  puts("PASS initial tree layout, narrow, wide, inactive and reactivated");
  puts("PASS four tabs, retained selections, stale commands, two widths, offline and close");
  return 0;
}
