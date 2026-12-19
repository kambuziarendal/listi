// SPDX-License-Identifier: MIT
// Use media-format-fixtures.py. Host: tag readers + projections. Haiku: also ReadAlbum.
#include "AudioMetadata.h"
#include "MediaTabs.h"
#include <chrono>
#include <fstream>
#include <iostream>
#include <sstream>
#include <set>
#include <cstdlib>
#ifdef __HAIKU__
#include <Application.h>
#else
// The generated titles are ASCII. Fail rather than silently folding other text.
uint32_t BUnicodeChar::ToLower(uint32_t c) { return c >= 'A' && c <= 'Z' ? c+32 : c; }
void BUnicodeChar::ToUTF8(uint32_t c, char** out) {
  if (c >= 128) std::abort();
  *(*out)++ = char(c);
}
#endif
using namespace Listi;
int main(int argc, char** argv) {
  if (argc!=2) return 2;
#ifdef __HAIKU__
  BApplication app("application/x-vnd.Listi-FormatProbe");
#endif
  const std::string root=std::string(argv[1])+"/";
  std::ifstream image(root+"art.png",std::ios::binary), cases(root+"cases");
  std::vector<uint8_t> art{std::istreambuf_iterator<char>(image),{}};
  if (art.empty() || !cases) return 2;
  std::set<std::string> seen;
  int failures=0;
  for (std::string line;std::getline(cases,line);) {
    std::istringstream fields(line);
    std::string file,format,t,c,d;
    std::getline(fields,file,'|'); std::getline(fields,format,'|');
    std::getline(fields,t,'|'); std::getline(fields,c,'|'); std::getline(fields,d);
    if (!seen.insert(file).second || d.empty()) return 2;
    auto path=root+file, name=file.substr(file.rfind('/')+1);
    bool tagged=t=="1", supported=format!="-";
    auto expected=c=="1"?art:std::vector<uint8_t>{};
    struct stat st{};
    if (lstat(path.c_str(),&st) || !S_ISREG(st.st_mode)) return 2;
    auto start=std::chrono::steady_clock::now();
    auto m=ReadAudioMetadata(path,st,true);
    auto a=ReadAlbumTags(path,st);
    auto light=ReadMusicTags(path,st);
    std::string errors;
    auto check=[&](bool ok,std::string field){if(!ok) errors+=" "+field;};
    check(m.valid==supported && (!supported || m.format==format),"format");
    auto tags=[&](const MusicTags& x,std::string key) {
      check(x.title==(tagged?"Blue":""),key+".title");
      check(x.artist==(tagged?"Liv":""),key+".artist");
      check(x.album==(tagged?"North":""),key+".album");
      check(x.track==(tagged?7:0),key+".track");
    };
    tags(m.tags,"metadata"); tags(a,"album"); tags(light,"light");
    check(m.tags.cover==expected && a.cover==expected && light.cover.empty(),"cover");
    auto timeOK=[&](int64_t ms){return supported?std::abs(ms-std::stoll(d))<=100:ms==0;};
    Album album;
#ifdef __HAIKU__
    album=ReadPanelAlbum(path.substr(0,path.rfind('/')));
#else
    AlbumTrack x;
    x.source={path,"fixture"}; x.tags=a;
    album.cover.swap(x.tags.cover);
    if (IsPanelFileOnly(path)) x.format="File";
    if (IsMusicFilename(path) || IsPanelBook(path) || IsPanelFileOnly(path))
      album.tracks.push_back(x);
#endif
    auto rows=AlbumRows(album,{},{},{},AlbumOrder::Original,false);
    MediaTabs tabs;
    check(tabs.Publish(tabs.Begin(),rows),"publish");
    auto visible=tabs.Visible();
    check(rows.size()==1 && visible.size()==1,"missing-row");
    if (album.tracks.size()==1) {
      tags(album.tracks[0].tags,"model");
      check(album.cover==expected,"model.cover");
      check(timeOK(album.tracks[0].tags.durationMs),"model.duration");
    }
    if (visible.size()==1) {
      auto& r=visible[0];
      check(r.part.title==(tagged?"Blue":name) && r.artist==(tagged?"Liv":"") &&
            r.album==(tagged?"North":"") && r.part.track==(tagged?7:0),"tab");
      check(timeOK(r.durationMs),"tab.duration");
      check(r.fileOnly==!supported,"file-only");
      if (!supported) {
        MusicSource selected{r.part.path,r.part.stamp};
        check(!AlbumQueue(visible,0,selected),"blocked");
        auto playable=r;
        playable.fileOnly=false;
        playable.part.path+="-other";
        auto q=AlbumQueue({r,playable},1,{playable.part.path,playable.part.stamp});
        check(q && q->index==0 && q->tracks.size()==1,"filtered queue");
      }
      tabs.Settings().query=tagged?"north":name;
      check(tabs.Visible().size()==1,"index");
      check(tabs.ToggleLibrary() && !tabs.CanPlay(),"library");
      const auto library=tabs.Visible();
      check(library.size()==1 && library[0].artist==r.artist && library[0].album==r.album &&
            library[0].part.track==r.part.track && library[0].part.title==r.part.title &&
            library[0].durationMs==r.durationMs && library[0].part.path.empty() &&
            library[0].part.stamp.empty() && library[0].fileOnly,"library fields");
    }
    const auto us=std::chrono::duration_cast<std::chrono::microseconds>(
        std::chrono::steady_clock::now()-start).count();
    if (!supported) check(us<250000,"slow");
    std::cout<<name<<" ms="<<a.durationMs<<" art="<<a.cover.size()<<" us="<<us
             <<(errors.empty()?" PASS":" FAIL")<<errors<<std::endl;
    failures+=!errors.empty();
  }
  if (seen.size()!=18) return 2;
  return failures?1:0;
}
