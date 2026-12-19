// SPDX-License-Identifier: MIT
#include "MediaTabs.h"
#include "AlbumPanelState.h"
#include <cassert>
#include <chrono>
#include <cstdio>
#ifndef __HAIKU__
#include <clocale>
#include <cwchar>
#include <cwctype>
// Local test adapter only. Native builds use Haiku's BUnicodeChar.
uint32_t BUnicodeChar::ToLower(uint32_t c) { return std::towlower(c); }
void BUnicodeChar::ToUTF8(uint32_t c, char** out) {
  std::mbstate_t state{};
  size_t n = std::wcrtomb(*out, c, &state);
  assert(n <= 4);
  *out += n;
}
#endif

int main() {
  using namespace Listi;
#ifndef __HAIKU__
  assert(std::setlocale(LC_CTYPE,"C.UTF-8"));
#endif
  assert(MediaTabs::Stacked(225, 330) && MediaTabs::Stacked(329, 330));
  assert(!MediaTabs::Stacked(330, 330) && !MediaTabs::Stacked(740, 330));
  AlbumRow a{{"/fixture/song","one","Øya","",1,1},"Åse","Natt",1000}, b=a;
  b.part.path="/other/song";
  b.part.stamp="two";
  b.part.title="Ada";
  for (int cycle=0; cycle<100; ++cycle) {
    MediaTabs x,y;
    AlbumPanelState panel;
    auto stale=x.Begin(), separate=y.Begin();
    assert(!x.Publish(separate,{b}) && !x.Switch(4));
    assert(x.Switch(1) && !x.Publish(stale,{a}) && !x.CanPlay());
    auto abandoned=x.Begin();
    assert(x.Switch(0) && !x.Publish(stale,{a}));
    auto current=x.Begin();
    assert(!x.Publish(abandoned,{b}) && x.Publish(current,{a,b}));
    assert(x.CanPlay() && !x.Publish(current,{b}));
    x.Settings().selection={a.part.path,a.part.stamp};
    x.Settings().order=AlbumOrder::Title;
    assert(x.Visible()[0].part.title=="Ada");
    x.Settings().query="øya";
    auto ticket=panel.Begin();
    assert(panel.Receive(ticket,x.Visible()));
    auto queue=panel.Play(ticket,0,x.Settings().selection);
    assert(queue && queue->tracks.size()==1);
    for (unsigned i=1;i<4;++i) {
      assert(x.Switch(i) && x.Type()==MediaTabs::kinds[i]);
      panel.Clear();
      assert(!panel.Play(ticket,0,{a.part.path,a.part.stamp}));
      assert(x.Settings().query.empty() && x.Settings().selection.path.empty());
      auto t=x.Begin();
      assert(x.Publish(t,{b}) && x.Visible().front().part.stamp=="two");
      x.Settings().query=std::to_string(i);
      x.Settings().selection={b.part.path,b.part.stamp};
    }
    assert(x.Switch(0) && x.Settings().order==AlbumOrder::Title);
    assert(x.Visible().size()==1 && SameAlbumRow(x.Visible()[0],x.Settings().selection));
    assert(x.ToggleLibrary() && x.Library() && !x.CanPlay() && !x.Begin());
    assert(x.Visible().size()==2 && x.Settings().query.empty());
    x.Settings().query="Ada";
    auto snapshot=x.Visible();
    assert(snapshot.size()==1 && snapshot[0].part.path.empty() && snapshot[0].part.stamp.empty());
    assert(snapshot[0].fileOnly && !AlbumQueue(snapshot,0,{}));
    assert(x.ToggleLibrary() && x.CanPlay() && x.Settings().query=="øya");
    assert(x.ToggleLibrary() && x.Settings().query=="Ada");
    auto stored=x.Snapshot("Twin");
    assert(stored.items.size()==2);
    auto wrong=stored;
    wrong.kind=MediaFolderKind::Podcast;
    assert(!x.SetSaved({wrong}) && !x.Saved());
    assert(x.SetSaved({stored,stored}) && x.Saved() && !x.CanPlay());
    auto all=x.Visible();
    std::set<std::pair<std::string,std::string>> pairs;
    for (auto& r:all) pairs.emplace(r.part.date,r.part.title);
    assert(all.size()==4 && pairs.size()==4);
    for (auto label:{"1 · Twin","2 · Twin"})
      for (auto title:{"Ada","Øya"}) assert(pairs.count({label,title})==1);
    for (auto& r:all) assert(r.fileOnly && r.part.path.empty() && r.part.stamp.empty());
    assert(!AlbumQueue(all,0,{}));
    x.Settings().query="2 · Twin";
    assert(x.Visible().size()==2 && x.Snapshot("Twin").items.empty());
    x.BackToFolder();
    assert(!x.Saved() && x.Settings().query=="Ada" && x.Visible().size()==1);
    x.Disconnect();
    assert(x.Snapshot("Twin").items.empty());
    assert(x.SetSaved({stored,stored}) && x.Visible().size()==2);
    x.BackToFolder();
    assert(!x.CanPlay() && !x.Begin() && x.Visible().size()==1);
    assert(x.ToggleLibrary() && x.Settings().query=="øya");
    assert(!x.CanPlay() && !x.Begin() && x.Visible().size()==1);
    assert(x.Switch(3) && !x.CanPlay() && x.Settings().query=="3");
    assert(queue->tracks[0].stamp=="one");
    y.Disconnect();
    assert(!y.Publish(separate,{b}) && !y.Loaded());
    x.Close();
    assert(!x.Switch(0) && !x.CanPlay() && x.Visible().empty());
    MediaTabs gone,reopened;
    auto late=gone.Begin();
    gone.Close();
    assert(!gone.Publish(late,{a}) && !reopened.Publish(late,{a}));
  }
  {
    MediaTabs tabs;
    for (unsigned i=0; i<4; ++i) {
      if (i) assert(tabs.Switch(i));
      auto pending=tabs.Begin();
      assert(tabs.ResetFolder() && !tabs.Publish(pending,{a}));
      assert(tabs.Publish(tabs.Begin(),{a}));
      tabs.Settings().query="previous";
      assert(tabs.ToggleLibrary() && !tabs.ResetFolder());
      tabs.Settings().query="other";
      assert(tabs.ToggleLibrary() && tabs.ResetFolder());
      assert(!tabs.Loaded() && tabs.Settings().query.empty());
      assert(tabs.Publish(tabs.Begin(),{b}));
      assert(tabs.ToggleLibrary() && tabs.Settings().query.empty());
      assert(tabs.ToggleLibrary());
      tabs.Settings().query=std::to_string(i);
    }
    for (unsigned i=0; i<4; ++i)
      assert(tabs.Switch(i) && tabs.Loaded() && tabs.Settings().query==std::to_string(i));
    tabs.Close();
    assert(!tabs.ResetFolder());
    MediaTabs reopened;
    assert(reopened.Current()==0 && !reopened.Loaded() && reopened.Settings().query.empty());
    puts("PASS four independent folder resets, pending scan, library, return and reopen");
  }
  {
    MediaTabs film;
    assert(film.Publish(film.Begin(),{a}) && film.Switch(3));
    auto stale=film.Begin();
    assert(film.ResetFolder() && !film.Publish(stale,{b}));
    AlbumRow folder{{"/mock/sub","d","sub",{}},{},{},0,true,true};
    AlbumRow movie{{"/mock/colors.mkv","v","colors.mkv",{}},{},{},0};
    AlbumRow sidecar{{"/mock/colors.srt","s","colors.srt",{}},{},{},0,true};
    assert(film.Publish(film.Begin(),{sidecar,movie,folder}));
    auto normal=film.Visible();
    auto all=film.Visible(true);
    assert(normal.size()==2 && normal[0].directory && normal[1].part.path==movie.part.path);
    assert(all.size()==3 && all[0].directory && all[1].fileOnly && !all[2].fileOnly);
    assert(!AlbumQueue(all,0,{"/mock/sub","d"}) && !AlbumQueue(all,1,{"/mock/colors.srt","s"}));
    auto q=AlbumQueue(all,2,{"/mock/colors.mkv","v"});
    assert(q && q->index==0 && q->tracks.size()==1);
    film.Settings().query="absent";
    assert(film.Visible().size()==1 && film.Visible()[0].directory);
    assert(film.ToggleLibrary() && !film.ResetFolder());
    auto snapshot=film.Snapshot("mock");
    assert(snapshot.items.size()==1 && snapshot.items[0].title=="colors.mkv");
    assert(film.ToggleLibrary() && film.ResetFolder() && !film.Loaded());
    assert(film.Settings().query.empty() && film.Switch(0) && film.Visible().size()==1);
    assert(film.Switch(3));
    film.Disconnect();
    assert(!film.ResetFolder() && !film.CanPlay());
    puts("PASS film navigation, sidecars, video-only snapshot and queue, stale scan, offline");
  }
  {
    MediaTabs music;
    AlbumRow c{{"/fixture/c","three","Blue","",1,2},"Liv","Natt",1000};
    AlbumRow d{{"/fixture/d","four","Dawn","",1,3},"Liv","Dag",2000};
    AlbumRow e{{"/fixture/e","five","No tags","",1,4},"","",3000};
    assert(music.Choices().artists.empty());
    assert(music.Publish(music.Begin(),{a,b,c,d,e}));
    auto& view=music.Settings();
    assert(music.Choices().artists.size()==3 && music.Choices().albums.size()==3);
    view.album="Natt";
    assert(music.Visible().size()==3);
    view.SelectArtist("Liv");
    assert(!view.album && music.Visible().size()==2);
    assert(music.Choices().albums==std::vector<std::string>({"Dag","Natt"}));
    view.album="Natt";
    auto rows=music.Visible();
    assert(rows.size()==1 && rows[0].part.path==c.part.path);
    auto queue=AlbumQueue(rows,0,{c.part.path,c.part.stamp});
    assert(queue && queue->tracks.size()==1 && queue->tracks[0].stamp=="three");
    view.query="bLuE";
    assert(music.Visible().size()==1);
    view.query="Dawn";
    assert(music.Visible().empty() && music.Choices().albums.size()==2);
    view.query.clear();
    view.SelectArtist("Åse");
    assert(!view.album && music.Choices().albums==std::vector<std::string>{"Natt"});
    assert(!AlbumQueue(music.Visible(),0,{c.part.path,c.part.stamp}));
    view.SelectArtist(std::string{});
    assert(music.Visible().size()==1 && music.Visible()[0].part.stamp=="five");
    view.SelectArtist(std::nullopt);
    assert(music.Visible().size()==5);
    view.SelectArtist("Liv");
    view.album="Dag";
    assert(music.Switch(1) && music.Choices().artists.empty() && music.Switch(0));
    assert(music.Visible().size()==1 && music.Visible()[0].part.stamp=="four");
    assert(music.ToggleLibrary() && music.Visible().size()==5);
    music.Settings().SelectArtist("Åse");
    music.Settings().query="ØYA";
    assert(music.Visible().size()==1 && music.Visible()[0].fileOnly);
    const auto snapshot=music.Snapshot("One");
    assert(snapshot.items.size()==5 && music.SetSaved({snapshot,snapshot}));
    assert(music.Visible().size()==10 && !music.CanPlay());
    music.Settings().SelectArtist("Liv");
    music.Settings().album="Dag";
    music.Settings().query="2 · One";
    assert(music.Visible().size()==1 && music.Visible()[0].part.title=="Dawn");
    assert(music.Visible()[0].part.path.empty() && music.Choices().artists.size()==3);
    music.BackToFolder();
    assert(music.Visible().size()==1 && music.Settings().query=="ØYA");
    assert(music.ToggleLibrary() && music.Visible().size()==1 && music.Settings().album=="Dag");
    music.Disconnect();
    assert(music.Choices().albums.size()==2 && !music.CanPlay());
    puts("PASS music columns: shared names, untagged, search, queue identity, tab and archive isolation");
  }
  {
    MediaTabs bulk;
    std::vector<AlbumRow> rows;
    const std::string prefix(180,'Z');
    for (int i=0;i<5000;++i) {
      auto row=a;
      row.artist=prefix+std::to_string(i%100);
      row.album="album-"+std::to_string(i/100);
      row.part.path="/bulk/"+std::to_string(i);
      row.part.stamp=std::to_string(i);
      rows.push_back(std::move(row));
    }
    assert(bulk.Publish(bulk.Begin(),std::move(rows)));
    assert(bulk.Choices().artists.size()==100 && bulk.Choices().albums.size()==50);
    bulk.Settings().SelectArtist(prefix+"99");
    bulk.Settings().album="album-49";
    bulk.Settings().query="øya";
    auto one=bulk.Visible();
    assert(one.size()==1 && one[0].part.stamp=="4999");
    assert(AlbumQueue(one,0,{"/bulk/4999","4999"}));
    puts("PASS 5000 music rows, 100 long artist keys, 50 shared album names, exact filtered identity");
  }
  auto chapter=a.part;
  chapter.startMs=500;
  SpokenLibrary library{{{"key","Book","Author",{a.part,chapter,b.part}}}};
  auto list=SpokenFileRows(library);
  assert(list.size()==2 && list.front().album=="Book" && !list.front().part.startMs);
  {
    auto third=b.part;
    third.path="/other2/song";
    third.stamp="three";
    third.date="2026-12-16";
    SpokenLibrary sample{{{"A","Twin","First",{a.part,chapter,b.part}},
                          {"B","Twin","Second",{third}}}};
    MediaTabs tabs;
    assert(tabs.Switch(1) && tabs.Publish(tabs.Begin(),SpokenFileRows(sample)));
    auto books=tabs.SpokenGroups();
    assert(books.size()==2 && books[0].count==2 && books[1].count==1);
    assert(books[0].title==books[1].title && books[0].id!=books[1].id);
    tabs.Settings().spokenGroup=books[1].id;
    auto rows=tabs.Visible();
    assert(rows.size()==1 && rows[0].artist=="Second" && rows[0].part.stamp=="three");
    assert(!AlbumQueue(rows,0,{a.part.path,a.part.stamp}));
    assert(tabs.Switch(2) && tabs.Publish(tabs.Begin(),SpokenFileRows(sample)));
    assert(tabs.Visible().size()==3 && tabs.Visible()[2].part.date=="2026-12-16");
    tabs.Settings().spokenGroup=tabs.SpokenGroups().front().id;
    tabs.Settings().query="øYa";
    assert(tabs.Visible().size()==1 && tabs.Visible()[0].part.stamp=="one");
    assert(tabs.ToggleLibrary() && !tabs.Spoken() && tabs.SpokenGroups().empty());
    assert(!tabs.CanPlay() && tabs.Snapshot("shows").items.size()==3);
    assert(tabs.Switch(1) && tabs.Visible().size()==1 && tabs.Visible()[0].part.stamp=="three");
    assert(tabs.Switch(2) && tabs.Visible().size()==1 && tabs.Visible()[0].part.stamp=="one");
    tabs.Disconnect();
    assert(!tabs.CanPlay() && tabs.Visible().size()==1);
    puts("PASS independent book/show selection, duplicate titles, no duplicate chapter, date, search, offline");
  }
  puts("PASS 100 four-tab cycles: late, cross-panel, filter, selection, offline, close, owned queue; widths and chapters");
}
