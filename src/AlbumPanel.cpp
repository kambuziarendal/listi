// SPDX-License-Identifier: MIT
#include "AlbumPanelState.h"
#include "AlbumWindow.h"
#include "PanelFilm.h"
#include "MusicFacetList.h"
#include "SpokenPanel.h"
#include "MediaTree.h"
#include "MessageStore.h"
#include "Common.h"
#include "MediaTabReader.h"
#include "MediaArchiveWorker.h"
#include <filesystem>
#include <NodeMonitor.h>
#include "DisplayPathBytes.h"
#include "FolderPlayer.h"
#include "Pane.h"
#include "PanelTools.h"
#include "ReadWorker.h"
#include <Button.h>
#include <Catalog.h>
#include <LayoutBuilder.h>
#include <ListView.h>
#include <ScrollView.h>
#include <StringItem.h>
#include <StringView.h>
#include <TextControl.h>
#include <Window.h>
#include <functional>

#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "AlbumPanel"
namespace Listi {
namespace {
constexpr uint32 saveList = 'apls', savedLists = 'aplr';
constexpr uint32 albumTools = 'apmt';
constexpr uint32 toggleLibrary = 'aplb';
constexpr uint32 changeTab = 'apmd', filter = 'apfi', sortRows = 'apsr', play = 'appl';

struct Tracks final : BListView {
  Tracks() : BListView("album tracks") {}
  std::function<void()> changed;
  MediaFilm film;
  std::function<void()> toggleFiles;
  void MouseDown(BPoint point) override {
    if (!toggleFiles || !(Window()->CurrentMessage()->GetInt32("buttons",0)&B_SECONDARY_MOUSE_BUTTON))
      return BListView::MouseDown(point);
    BPopUpMenu menu("film");
    menu.AddItem(film.MenuItem(new BMessage('apfa')));
    if (menu.Go(ConvertToScreen(point),false,true) && toggleFiles) toggleFiles();
  }
  void SelectionChanged() override {
    BListView::SelectionChanged();
    if (changed) changed();
  }
};

class AlbumPanel final : public BGroupView {
  friend struct ::MediaTreeProbe;
  BGroupView* player;
  std::array<std::string,4> folders;
  std::array<MediaTabReader::Identity,4> roots;
  MediaTabs tabs;
  PanelFilmImages images;
  MediaTree* tree;
  std::string treeStore;
  BMessage initialTree;
  void SaveTreeChoice() {
    if (treeStore.empty()) return;
    BMessage now;
    tree->Save(now);
    if (initialTree.GetBool("media:tree:shown",true)==now.GetBool("media:tree:shown",true)
        && initialTree.GetFloat("media:tree:share",0)==now.GetFloat("media:tree:share",0)) return;
    try {
      SaveMessageStore(treeStore,now);
      initialTree=now;
    } catch (const std::exception&) {
      fprintf(stderr,"Media tree settings not saved\n");
    }
  }
  bool Film() const { return tabs.Type()==MediaFolderKind::Video && !tabs.Library(); }
  const std::string& Folder() const { return folders[tabs.Current()]; }
  MediaTabReader::Identity Root() const { return roots[tabs.Current()]; }
  void NavigateFolder(const std::string& folder, const std::string& stamp={}) {
    if (tabs.Library() || !tabs.Online() || folder.empty() || folder.front()!='/' || folder==Folder()) return;
    struct stat st{};
    if (lstat(folder.c_str(),&st) || !S_ISDIR(st.st_mode) || st.st_dev!=Root().first
        || (!stamp.empty() && MusicFileStamp(st)!=stamp) || !tabs.ResetFolder()) return;
    if (tabs.Type()==MediaFolderKind::Music) {
      if (music) music->cancelled.store(true);
      RetireReadWorker(artWorker);
      cover->SetCover(nullptr);
      if (!cover->IsHidden(cover)) cover->Hide();
      artSet=false;
      music.reset();
    }
    folders[tabs.Current()]=folder;
    roots[tabs.Current()]={st.st_dev,st.st_ino};
    ShowTab();
  }
  BGroupView* strip = new BGroupView("media tabs", B_VERTICAL, 2);
  BGroupView* details = new BGroupView("album details", B_VERTICAL, 4);
  std::array<BButton*,4> buttons{};
  BGroupView* controls = new BGroupView("album controls", B_VERTICAL, 4);
  float tabWidth = 0;
  ReadWorker *worker = nullptr, *artWorker = nullptr;
  std::shared_ptr<MediaTabResult> result, music;
  BGroupView* archiveBar = new BGroupView("saved lists bar", B_HORIZONTAL,4);
  BButton *saveListButton, *savedListsButton;
  ReadWorker* archiveWorker = nullptr;
  std::shared_ptr<ArchiveRequest> requestList;
  bool watching = false;
  AlbumPanelState state;
  AlbumPanelState::Ticket ticket;
  Tracks* tracks = new Tracks;
  BGroupView* facets = new BGroupView("music filters",B_HORIZONTAL,6);
  MusicFacetList* artists = new MusicFacetList("music artists");
  MusicFacetList* albums = new MusicFacetList("music albums");
  SpokenPanel *books, *podcasts, *spoken=nullptr;
  void PopulateSpoken() {
    if (!tabs.Spoken() || !tabs.Loaded()) return;
    spoken=tabs.Type()==MediaFolderKind::Podcast ? podcasts : books;
    spoken->Populate(tabs,tabs.Settings().spokenGroup,B_TRANSLATE_CONTEXT("All","MainWindowMenu"),
        [this](size_t id) {
          if (!tabs.Spoken() || !tabs.Loaded() || tabs.Settings().spokenGroup==id) return;
          tabs.Settings().spokenGroup=id;
          Rebuild();
        });
  }
  void PopulateMusic(bool refreshArtists=true) {
    if (tabs.Type()!=MediaFolderKind::Music || !tabs.Loaded()) return;
    const auto choices=tabs.Choices();
    const auto& settings=tabs.Settings();
    const auto* all=B_TRANSLATE_CONTEXT("All","MainWindowMenu");
    const auto* unknown=B_TRANSLATE_CONTEXT("Unknown","PropertiesWindow");
    if (refreshArtists) artists->Populate(choices.artists,settings.artist,all,unknown);
    albums->Populate(choices.albums,settings.album,all,unknown);
    if (facets->IsHidden(facets)) facets->Show();
  }
  BButton *close, *start, *sort, *library, *more;
  BTextControl* search;
  BStringView* status;
  CoverView* cover = new CoverView("album panel cover", 112);
  BStringView *title = new BStringView("album title", ""),
              *artist = new BStringView("album artist", "");
  bool artSet = false;
  int64 revision = 0, tabRevision = 0;
  std::optional<size_t> active;
  MusicSource clicked;

  void BindSelection() {
    ++revision;
    auto i = tracks->CurrentSelection();
    auto rows = state.Visible();
    bool valid = rows && i >= 0 && size_t(i) < rows->size();
    clicked = {};
    if (valid) {
      auto& part = (*rows)[i].part;
      clicked = {part.path, part.stamp};
    }
    if (valid && !tabs.Library()) tabs.Settings().selection = clicked;
    if (spoken && tabs.Online()) {
      if (valid) spoken->Request(clicked);
      else if (rows && !rows->empty()) {
        const auto& first=rows->front().part;
        spoken->Request({first.path,first.stamp});
      } else spoken->Cancel();
    }
    BMessage action(play);
    action.AddInt64("revision", revision);
    start->SetMessage(new BMessage(action));
    tracks->SetInvocationMessage(new BMessage(action));
    start->SetEnabled(valid && !(*rows)[i].fileOnly && tabs.CanPlay() && PlaybackAvailable());
  }
  void Clear() {
    images.Reset();
    tracks->changed = {};
    while (tracks->CountItems()) delete tracks->RemoveItem(tracks->CountItems()-1);
    active.reset();
    state.Clear();
  }
  std::string Label(size_t i) const {
    auto& r = state.Visible()->at(i);
    auto& p = r.part;
    std::string s = active == i ? "▶  " : "    ";
    if (tabs.Saved()) s += DisplayPathBytes(p.date) + "   ·   ";
    if (tabs.Library()) {
      for (auto field : {&r.artist, &r.album})
        if (!field->empty()) s += DisplayPathBytes(*field) + "   ·   ";
    }
    if (tabs.Spoken() && tabs.Type()==MediaFolderKind::Podcast && !p.date.empty())
      s+=DisplayPathBytes(p.date)+"  ·  ";
    if (tabs.Spoken() && tabs.Type()==MediaFolderKind::Audiobook && p.disc)
      s+=std::to_string(p.disc)+" / ";
    if (r.directory) s += "▸  ";
    if (p.track) s += std::to_string(p.track) + ".  ";
    s += DisplayPathBytes(p.title);
    if (!tabs.Library()) for (auto field : {&r.artist, &r.album})
      if (!field->empty()) s += "   ·   " + DisplayPathBytes(*field);
    if (r.durationMs > 0) {
      const auto seconds = r.durationMs / 1000;
      s += "   ·   " + std::to_string(seconds / 60) + (seconds % 60 < 10 ? ":0" : ":")
          + std::to_string(seconds % 60);
    }
    return s;
  }
  void Rebuild() {
    const auto selected = tabs.Settings().selection;
    Clear();
    ticket = state.Begin();
    state.Receive(ticket, tabs.Visible(tracks->film.ShowingAll()));
    const auto& rows = *state.Visible();
    int32 keep = -1;
    for (size_t i=0; i<rows.size(); ++i) {
      std::unique_ptr<BStringItem> item;
      if (Film() && !rows[i].fileOnly) item=std::make_unique<FilmTrack>(Label(i).c_str());
      else item=std::make_unique<BStringItem>(Label(i).c_str());
      if (!tracks->AddItem(item.get())) {
        Clear();
        BindSelection();
        status->SetText(B_TRANSLATE("Cannot display tracks"));
        return;
      }
      item.release();
      if (!tabs.Library() && SameAlbumRow(rows[i], selected)) keep = int32(i);
    }
    library->SetEnabled(tabs.Loaded());
    const std::string prefix = !tabs.Saved() && tabs.Online() ? "" : std::string(B_TRANSLATE("Offline")) + "  ·  ";
    status->SetText((prefix + std::to_string(rows.size()) + "  ·  " + (tabs.Saved() ? std::string(B_TRANSLATE("Saved lists")) : DisplayPathBytes(Folder()))).c_str());
    tracks->changed = [this] { BindSelection(); };
    if (keep >= 0) tracks->Select(keep);
    BindSelection();
    UpdateActive();
  }
  void CancelLoad() {
    if (result) result->cancelled.store(true);
    RetireReadWorker(worker);
    result.reset();
  }
  void Disconnect(bool refresh) {
    tabs.Disconnect();
    if (spoken) spoken->Cancel();
    tree->SetActive(false);
    tracks->toggleFiles={};
    images.Reset();
    saveListButton->SetEnabled(false);
    CancelLoad();
    if (music) music->cancelled.store(true);
    RetireReadWorker(artWorker);
    if (refresh) Rebuild();
  }
  void UpdateSort() {
    switch (tabs.Settings().order) {
      case AlbumOrder::Title: sort->SetLabel(B_TRANSLATE("Title")); break;
      case AlbumOrder::Artist: sort->SetLabel(B_TRANSLATE("Artist")); break;
      case AlbumOrder::Album: sort->SetLabel(B_TRANSLATE("Album")); break;
      default: sort->SetLabel(B_TRANSLATE("Track")); break;
    }
  }
  void Arrange(float width) {
    const char* backLabel = width < 350 ? "←" : B_TRANSLATE("Back to folder");
    if (std::string(close->Label()) != backLabel) close->SetLabel(backLabel);
    const auto axis = MediaTabs::Stacked(width, tabWidth) ? B_VERTICAL : B_HORIZONTAL;
    if (strip->GroupLayout()->Orientation() != axis) strip->GroupLayout()->SetOrientation(axis);
    if (controls->GroupLayout()->Orientation() != axis)
      controls->GroupLayout()->SetOrientation(axis);
    bool show = !tabs.Saved() && tabs.Current()==0 && music && width >= 350;
    if (show == details->IsHidden(details)) {
      if (show) details->Show(); else details->Hide();
    }
  }
  void MarkTab() {
    for (unsigned i=0; i<buttons.size(); ++i)
      buttons[i]->SetValue(i==tabs.Current() ? B_CONTROL_ON : B_CONTROL_OFF);
  }
  void StopArchive() {
    requestList.reset();
    RetireReadWorker(archiveWorker);
  }
  void Archive(bool save) {
    if (requestList || !tabs.Library() || !tabs.Loaded()) return;
    tabs.Settings().query=search->Text();
    if (tabs.Saved()) {
      if (!save) { tabs.BackToFolder(); ShowTab(); }
      return;
    }
    if (save && !tabs.Online()) return;
    auto job=std::make_shared<ArchiveRequest>();
    job->snapshot.kind=tabs.Type();
    if (save) {
      auto folder=std::filesystem::path(Folder()).filename().string();
      job->snapshot=tabs.Snapshot(folder.empty() ? B_TRANSLATE("Folder") : folder);
      if (job->snapshot.items.empty()) return;
      job->source=Folder()+":"+std::to_string(Root().first)+":"+std::to_string(Root().second);
    }
    archiveWorker=new MediaArchiveWorker(job);
    if (!StartReadWorker(archiveWorker) || archiveWorker->PostMessage(MediaArchiveWorker::run)!=B_OK) {
      StopArchive();
      status->SetText(B_TRANSLATE("Library unavailable"));
      return;
    }
    requestList=job;
    saveListButton->SetEnabled(false);
    savedListsButton->SetEnabled(false);
    status->SetText(B_TRANSLATE("Working…"));
  }
  void FinishArchive() {
    if (!requestList || !requestList->done.load()) return;
    auto job=std::move(requestList);
    StopArchive();
    saveListButton->SetEnabled(tabs.Online());
    savedListsButton->SetEnabled(true);
    if (job->failed) status->SetText(B_TRANSLATE("Library unavailable"));
    else if (!job->source.empty()) status->SetText(B_TRANSLATE("List saved"));
    else {
      tabs.Settings().query=search->Text();
      if (tabs.SetSaved(std::move(job->saved))) ShowTab();
    }
  }
  void ShowTab() {
    if (spoken) spoken->Deactivate();
    spoken=nullptr;
    StopArchive();
    CancelLoad();
    Clear();
    BindSelection();
    MarkTab();
    if (!facets->IsHidden(facets)) facets->Hide();
    PopulateMusic();
    PopulateSpoken();
    tree->SetNavigationEpoch(++tabRevision);
    tree->SetActive(!tabs.Library() && tabs.Online());
    if (!tabs.Library() && tabs.Online()) tree->ShowPath(Folder());
    tracks->toggleFiles={};
    if (Film() && tabs.Online()) {
      tracks->toggleFiles=[this] {
        tracks->film.Toggle();
        if (tabs.Loaded()) Rebuild();
      };
    }
    library->SetValue(tabs.Library() ? B_CONTROL_ON : B_CONTROL_OFF);
    library->SetEnabled(tabs.Loaded());
    auto* request = new BMessage(sortRows);
    request->AddInt64("tabRevision", tabRevision);
    sort->SetMessage(request);
    auto* tools = new BMessage(albumTools);
    tools->AddInt64("tabRevision",tabRevision);
    more->SetMessage(tools);
    const bool localMusic = tabs.Type()==MediaFolderKind::Music && !tabs.Library() && tabs.Online();
    if (localMusic == more->IsHidden(more)) {
      if (localMusic) more->Show(); else more->Hide();
    }
    if (tabs.Library()==archiveBar->IsHidden(archiveBar)) {
      if (tabs.Library()) archiveBar->Show(); else archiveBar->Hide();
    }
    for (auto* b:{saveListButton,savedListsButton}) {
      auto* action=new BMessage(b==saveListButton ? saveList : savedLists);
      action->AddInt64("tabRevision",tabRevision);
      b->SetMessage(action);
    }
    saveListButton->SetEnabled(tabs.Online() && !tabs.Saved());
    savedListsButton->SetEnabled(true);
    savedListsButton->SetLabel(tabs.Saved() ? B_TRANSLATE("Current") : B_TRANSLATE("Saved"));
    auto* toggle = new BMessage(toggleLibrary);
    toggle->AddInt64("tabRevision",tabRevision);
    library->SetMessage(toggle);
    search->SetText(tabs.Settings().query.c_str());
    UpdateSort();
    Arrange(Bounds().Width());
    if (tabs.Loaded() || !tabs.Online()) return Rebuild();
    status->SetText(B_TRANSLATE("Reading media…"));
    result = std::make_shared<MediaTabResult>();
    result->ticket = tabs.Begin();
    worker = new MediaTabReader(this,result,Folder(),Root(),tabs.Type());
    if (!StartReadWorker(worker) || worker->PostMessage(MediaTabReader::load) != B_OK) {
      CancelLoad();
      status->SetText(B_TRANSLATE("Cannot read album"));
    }
  }
public:
  AlbumPanel(int32 side, std::string folder, MediaTabReader::Identity id, BGroupView* dock)
      : BGroupView("album panel", B_VERTICAL, 4), player(dock) {
    folders.fill(folder);
    roots.fill(id);
    SetFlags(Flags() | B_PULSE_NEEDED | B_FRAME_EVENTS);
    const char* ids[] = {"tab music", "tab books", "tab podcasts", "tab film"};
    const char* names[] = {B_TRANSLATE("Music"), B_TRANSLATE("Audiobooks"),
                           B_TRANSLATE("Podcasts"), B_TRANSLATE("Film")};
    for (unsigned i=0; i<buttons.size(); ++i) {
      auto* msg = new BMessage(changeTab);
      msg->AddInt32("tab",i);
      buttons[i] = new BButton(ids[i],names[i],msg);
      buttons[i]->SetBehavior(BButton::B_TOGGLE_BEHAVIOR);
    }
    BLayoutBuilder::Group<>(strip)
      .AddGroup(B_HORIZONTAL, 2).Add(buttons[0]).Add(buttons[1]).End()
      .AddGroup(B_HORIZONTAL, 2).Add(buttons[2]).Add(buttons[3]).End();
    auto* back = new BMessage(kClosePanelPage);
    back->AddInt32("pane",side);
    back->AddInt32("closingPage",int32(PanelPage::Album));
    more = new BButton("album tools", "…", new BMessage(albumTools));
    more->SetToolTip(B_TRANSLATE_CONTEXT("Album view…","MainWindowMenu"));
    library = new BButton("album library", B_TRANSLATE("Library"), new BMessage(toggleLibrary));
    library->SetBehavior(BButton::B_TOGGLE_BEHAVIOR);
    close = new BButton("close album", B_TRANSLATE("Back to folder"), back);
    close->SetExplicitMinSize(BSize(32,B_SIZE_UNSET));
    close->SetToolTip(B_TRANSLATE("Back to folder"));
    start = new BButton("album play", B_TRANSLATE("Play"), new BMessage(play));
    start->SetEnabled(false);
    search = new BTextControl("album search", B_TRANSLATE("Filter:"), "", nullptr);
    search->SetExplicitMinSize(BSize(78, B_SIZE_UNSET));
    search->SetModificationMessage(new BMessage(filter));
    sort = new BButton("album sort", B_TRANSLATE("Track"), new BMessage(sortRows));
    status = new BStringView("album status", B_TRANSLATE("Reading local album…"));
    status->SetExplicitMinSize(BSize(10,B_SIZE_UNSET));
    status->SetTruncation(B_TRUNCATE_MIDDLE);
    for (auto* label : {title, artist}) {
      label->SetExplicitMinSize(BSize(112, B_SIZE_UNSET));
      label->SetExplicitMaxSize(BSize(112, B_SIZE_UNSET));
      label->SetTruncation(B_TRUNCATE_END);
    }
    BLayoutBuilder::Group<>(details).Add(cover).Add(title).Add(artist).AddGlue();
    BLayoutBuilder::Group<>(controls).Add(search).AddGroup(B_HORIZONTAL,4)
      .Add(sort).Add(start).End();
    saveListButton=new BButton("save list",B_TRANSLATE("Save list"),new BMessage(saveList));
    savedListsButton=new BButton("saved lists",B_TRANSLATE("Saved"),new BMessage(savedLists));
    BLayoutBuilder::Group<>(archiveBar).Add(saveListButton).Add(savedListsButton);
    archiveBar->Hide();
    details->Hide();
    cover->Hide();
    tree=new MediaTree(this,new BScrollView("album scroll",tracks,0,true,true));
    tree->SetActive(false);
    try {
      std::string file=SettingsPath(side ? "PanelFilmRight" : "PanelFilmLeft").String();
      if (!file.empty() && file.front()=='/') {
        tree->Restore(LoadMessageStore(file,true));
        tree->Save(initialTree);
        treeStore=file;
      }
    } catch (const std::exception&) {}
    auto column=[](MusicFacetList* list,const char* name,const char* label) {
      auto* scroll=new BScrollView(name,list,0,true,true);
      scroll->SetExplicitMinSize(BSize(64,52));
      scroll->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED,110));
      auto* header=new BStringView(name,label);
      header->SetTruncation(B_TRUNCATE_END);
      auto* group=new BGroupView(B_VERTICAL,2);
      BLayoutBuilder::Group<>(group).Add(header,0).Add(scroll);
      return group;
    };
    BLayoutBuilder::Group<>(facets)
        .Add(column(artists,"artist column",B_TRANSLATE("Artist")))
        .Add(column(albums,"album column",B_TRANSLATE("Album")));
    facets->Hide();
    artists->changed=[this](auto value) {
      if (tabs.Type()!=MediaFolderKind::Music || !tabs.Loaded() || tabs.Settings().artist==value) return;
      tabs.Settings().SelectArtist(std::move(value));
      PopulateMusic(false);
      Rebuild();
    };
    albums->changed=[this](auto value) {
      if (tabs.Type()!=MediaFolderKind::Music || !tabs.Loaded() || tabs.Settings().album==value) return;
      tabs.Settings().album=std::move(value);
      Rebuild();
    };
    books=new SpokenPanel(false,B_TRANSLATE("Audiobooks"));
    podcasts=new SpokenPanel(true,B_TRANSLATE("Podcasts"));
    BLayoutBuilder::Group<>(this,B_VERTICAL,4).SetInsets(4)
      .AddGroup(B_HORIZONTAL,4).Add(status).Add(more,0).Add(library,0).Add(close,0).End()
      .Add(strip,0)
      .Add(archiveBar,0)
      .Add(controls,0)
      .Add(facets,0)
      .Add(books,0).Add(podcasts,0)
      .AddGroup(B_HORIZONTAL, 6)
        .Add(details,0)
        .Add(tree)
      .End();
  }
  ~AlbumPanel() override {
    StopArchive();
    if (spoken) spoken->Deactivate();
    artists->changed={};
    albums->changed={};
    tabs.Close();
    CancelLoad();
    if (music) music->cancelled.store(true);
    RetireReadWorker(artWorker);
    Clear();
  }
  void FrameResized(float w, float h) override {
    BGroupView::FrameResized(w,h);
    Arrange(w);
  }
  void DetachedFromWindow() override {
    SaveTreeChoice();
    if (watching) stop_watching(BMessenger(this));
    StopArchive();
    watching = false;
    Disconnect(false);
    BGroupView::DetachedFromWindow();
  }
  void AttachedToWindow() override {
    BGroupView::AttachedToWindow();
    BindPanelClose(*close,*this);
    start->SetTarget(this);
    sort->SetTarget(this);
    more->SetTarget(this);
    library->SetTarget(this);
    saveListButton->SetTarget(this);
    savedListsButton->SetTarget(this);
    search->SetTarget(this);
    tracks->SetTarget(this);
    tabWidth = 24;
    for (auto* button : buttons) {
      button->SetTarget(this);
      tabWidth += button->MinSize().width;
    }
    const auto pairWidth = [&](int i) {
      return buttons[i]->MinSize().width + buttons[i+1]->MinSize().width + 6;
    };
    strip->SetExplicitMinSize(BSize(std::max(pairWidth(0), pairWidth(2)), B_SIZE_UNSET));
    const float actions = sort->MinSize().width + start->MinSize().width + 6;
    controls->SetExplicitMinSize(BSize(std::max(actions, search->MinSize().width), B_SIZE_UNSET));
    tabWidth = std::max(tabWidth, actions + search->MinSize().width + 16);
    watching = watch_node(nullptr,B_WATCH_MOUNT,BMessenger(this)) == B_OK;
    if (!watching) tabs.Disconnect();
    ShowTab();
  }
  void Pulse() override {
    FinishArchive();
    if (spoken && tabs.Online()) spoken->Finish();
    if (Film() && tabs.Online() && state.Visible()) images.Pulse(*tracks,*state.Visible());
    if (result && result->complete.load()) {
      if (!result->error.empty()) {
        status->SetText(result->error.c_str());
        CancelLoad();
      } else if (tabs.Publish(result->ticket, std::move(result->rows))) {
        if (tabs.Current()==0) {
          music = result;
          artWorker = worker;
          worker = nullptr;
          title->SetText(DisplayPathBytes(music->info.title).c_str());
          artist->SetText(DisplayPathBytes(music->info.artist).c_str());
          title->SetToolTip(title->Text());
          artist->SetToolTip(artist->Text());
          Arrange(Bounds().Width());
        } else RetireReadWorker(worker);
        result.reset();
        PopulateMusic();
        PopulateSpoken();
        Rebuild();
      } else CancelLoad();
    }
    if (!artSet && tabs.Online() && music && music->artworkReady.load()) {
      artSet = true;
      RetireReadWorker(artWorker);
      if (music->artwork) {
        cover->SetCover(music->artwork.get());
        cover->Show();
      }
    }
    UpdateActive();
  }
  void UpdateActive() {
    if (!tabs.Online() || !state.Visible()) return;
    SpokenPart part{};
    auto next = CurrentFolderTrack(player,part) ? state.Active(part) : std::nullopt;
    if (next == active) return;
    auto previous = active;
    active = next;
    for (auto index : {previous,active}) if (index) {
      auto* item = static_cast<BStringItem*>(tracks->ItemAt(int32(*index)));
      item->SetText(Label(*index).c_str());
      tracks->InvalidateItem(int32(*index));
    }
  }
  void MessageReceived(BMessage* m) override {
    if (m->what==kNavigate && m->GetBool("tree",false)) {
      if (m->GetInt64("treeEpoch",-1)==tabRevision) NavigateFolder(m->GetString("path",""));
      return;
    }
    if (m->what == B_NODE_MONITOR && m->GetInt32("opcode",0)==B_DEVICE_UNMOUNTED) {
      if (m->GetInt32("device",-1)==Root().first) Disconnect(true);
      return;
    }
    if (m->what == MediaTabReader::ready) return Pulse();
    if (m->what==saveList || m->what==savedLists) {
      if (m->GetInt64("tabRevision",-1)==tabRevision) Archive(m->what==saveList);
      return;
    }
    if (m->what == albumTools) {
      if (m->GetInt64("tabRevision",-1)!=tabRevision || !tabs.Online()
          || tabs.Library() || tabs.Type()!=MediaFolderKind::Music) return;
      struct stat st{};
      if (!lstat(Folder().c_str(),&st) && S_ISDIR(st.st_mode)
          && st.st_dev==Root().first && st.st_ino==Root().second) OpenAlbumWindow(Folder());
      return;
    }
    if (m->what == toggleLibrary) {
      if (m->GetInt64("tabRevision",-1) == tabRevision && tabs.Loaded()) {
        tabs.Settings().query = search->Text();
        if (tabs.ToggleLibrary()) ShowTab();
      } else library->SetValue(tabs.Library() ? B_CONTROL_ON : B_CONTROL_OFF);
      return;
    }
    if (m->what == changeTab) {
      tabs.Settings().query = search->Text();
      if (tabs.Switch(m->GetInt32("tab",-1))) ShowTab();
      else MarkTab();
      return;
    }
    if (m->what == filter || m->what == sortRows) {
      auto& settings = tabs.Settings();
      if (m->what == sortRows) {
        if (m->GetInt64("tabRevision",-1) != tabRevision) return;
        auto& order = settings.order;
        if (order == AlbumOrder::Original) order = AlbumOrder::Title;
        else if (order == AlbumOrder::Title) order = AlbumOrder::Artist;
        else if (order == AlbumOrder::Artist) order = AlbumOrder::Album;
        else order = AlbumOrder::Original;
        UpdateSort();
      } else if (settings.query == search->Text()) return;
      settings.query = search->Text();
      if (tabs.Loaded()) Rebuild();
      return;
    }
    if (m->what == play) {
      if (!tabs.CanPlay() || m->GetInt64("revision",-1)!=revision) return;
      const auto index=tracks->CurrentSelection();
      const auto* rows=state.Visible();
      if (Film() && rows && index>=0 && size_t(index)<rows->size() && (*rows)[index].directory
          && SameAlbumRow((*rows)[index],clicked)) return NavigateFolder(clicked.path,clicked.stamp);
      if (!PlaybackAvailable()) return;
      auto queue = state.Play(ticket,tracks->CurrentSelection(),clicked);
      if (!queue) return;
      if (tabs.Current()==0 && music && artSet && music->artwork)
        PlayAlbumTracks(player,std::move(queue->tracks),queue->index,music->artwork);
      else
        PlayTracks(player,std::move(queue->tracks),queue->index);
      return;
    }
    BGroupView::MessageReceived(m);
  }
};
}
void PanelTools::OpenAlbum(BGroupView* player) {
  if (current == PanelPage::Files && player)
    Open(PanelPage::Album, new AlbumPanel(pane,files.Path(),files.FolderIdentity(),player));
}
}
