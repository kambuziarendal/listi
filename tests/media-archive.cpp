// SPDX-License-Identifier: MIT
#include "MediaArchive.h"
#include "SpokenLibrary.h"
#include <cassert>
#include <cstdio>
#include <fstream>
#include <sqlite3.h>
#include <unistd.h>
using namespace Listi;
template<class F> void rejects(F f) {
  try { f(); } catch (const std::exception&) { return; }
  assert(false);
}
int main(int argc,char** argv) {
  assert(argc==3);
  std::string db=argv[1];
  using K=MediaFolderKind;
  MediaSnapshot list{"Twin",K::Music,{{"Åse","Øya","One",1,1,1234},{"Åse","Øya","Two",1,2,3400}}};
  if (std::string(argv[2])=="create") {
    assert(access(db.c_str(),F_OK)!=0);
    assert(LoadMediaSnapshots(db,K::Music).empty() && access(db.c_str(),F_OK)!=0);
    SaveMediaSnapshot(db,"/unmounted/one/Twin",list);
    SaveMediaSnapshot(db,"/unmounted/one/Twin",list);
    SaveMediaSnapshot(db,"/unmounted/two/Twin",list);
    list.kind=K::Podcast;
    SaveMediaSnapshot(db,"/unmounted/one/Twin",list);
    ListeningMark mark{"test","stamp",4321,ListeningStatus::InProgress};
    SaveListeningMark(db+".marks","one",mark);
    assert(mark.revision==1);
    return 0;
  }
  auto restored=LoadMediaSnapshots(db,K::Music);
  assert(restored.size()==2 && LoadMediaSnapshots(db,K::Podcast).size()==1);
  assert(LoadMediaSnapshots(db,K::Video).empty());
  for (auto& s:restored) {
    assert(s.folder=="Twin" && s.items.size()==2);
    auto& t=s.items[1];
    assert(t.title=="Two" && t.artist=="Åse" && t.album=="Øya" && t.number==2 &&
           t.disc==1 && t.ordinal==1 && t.durationMs==3400);
  }
  std::ifstream in(db,std::ios::binary);
  std::string bytes((std::istreambuf_iterator<char>(in)),{});
  assert(bytes.find("/unmounted/")==std::string::npos);
  sqlite3* file=nullptr;
  assert(sqlite3_open(db.c_str(),&file)==SQLITE_OK);
  assert(sqlite3_exec(file,"CREATE TRIGGER interrupt BEFORE INSERT ON rows_v1 WHEN NEW.pos=1 "
    "BEGIN SELECT RAISE(ABORT,'interrupted'); END",nullptr,nullptr,nullptr)==SQLITE_OK);
  sqlite3_close(file);
  rejects([&]{SaveMediaSnapshot(db,"third",list);});
  assert(LoadMediaSnapshots(db,K::Music).size()==2);
  list.items.resize(5000);
  rejects([&]{SaveMediaSnapshot(db,"full",list);});
  assert(LoadMediaSnapshots(db,K::Music).size()==2);
  list.items.resize(1);
  SaveMediaSnapshot(db,"third",list);
  assert(LoadMediaSnapshots(db,K::Music).size()==3);
  list.folder="/unsafe";
  rejects([&]{SaveMediaSnapshot(db,"bad",list);});
  assert(symlink(db.c_str(),(db+".link").c_str())==0);
  rejects([&]{LoadMediaSnapshots(db+".link",K::Music);});
  auto mark=LoadListeningMarks(db+".marks").at("one");
  assert(mark.ms==4321 && mark.revision==1);
  auto stale=mark;
  SaveListeningMark(db+".marks","one",mark);
  rejects([&]{SaveListeningMark(db+".marks","one",stale);});
  puts("PASS reopen, same folder labels, dedup, tag fidelity, no source paths, rollback, retry, limits, symlink rejection, listening CAS");
}
