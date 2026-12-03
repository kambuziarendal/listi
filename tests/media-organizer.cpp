// SPDX-License-Identifier: MIT
#include "MediaOrganizer.h"
#include "Trash.h"
#include <Application.h>
#include <Autolock.h>
#include <Button.h>
#include <MenuField.h>
#include <MenuItem.h>
#include <Menu.h>
#include <Node.h>
#include <TextView.h>
#include <String.h>
#include <cstdlib>
#include <iterator>
#include <Window.h>
#include <cassert>
#include <filesystem>
#include <fstream>
#include <unistd.h>

namespace fs = std::filesystem;
using namespace Listi;

static std::string Contents(const fs::path& file) {
  std::ifstream f(file,std::ios::binary);
  assert(f);
  return {std::istreambuf_iterator<char>(f),std::istreambuf_iterator<char>()};
}
static bool Text(BWindow* w,const std::string& expected) {
  BAutolock lock(w);
  return std::string(dynamic_cast<BTextView*>(w->FindView("organizer preview"))->Text()).find(expected)!=std::string::npos;
}
template<class F> void Wait(F f) {
  for (int i=0;i<500;++i) { if (f()) return; snooze(20000); }
  throw std::runtime_error("Timed out waiting for organizer");
}
static void Click(BWindow* w,const char* name) {
  BAutolock lock(w);
  auto* b = dynamic_cast<BButton*>(w->FindView(name));
  assert(b && b->IsEnabled() && b->Invoke()==B_OK);
}
static void Close(BWindow* w) { assert(w->Lock()); w->Quit(); }

int main() {
  BApplication app("application/x-vnd.Listi-organizer-test");
  char scratch[]="/boot/home/listi-organizer-XXXXXX";
  assert(mkdtemp(scratch));
  fs::path dir(scratch);
  fs::path video="tests/inspector-video.mp4";
  const std::string episode="Island.S02E03.mp4", side="Island.S02E03.nb-NO.srt";
  const std::string vtt = "Island.S02E03.en.vtt", ass = "Island.S02E03.ASS";
  const std::string vttText = "WEBVTT\n\n00:00:01.000 --> 00:00:02.000\nWelcome\n";
  const std::string assText = "[Script Info]\nScriptType: v4.00+\n[Events]\n";
  fs::copy_file(video,dir/episode);
  std::ofstream(dir/side)<<"captions";
  std::ofstream(dir/vtt) << vttText;
  std::ofstream(dir/ass) << assText;
  std::ofstream(dir/"general.srt")<<"unrelated";
  fs::copy_file(video,dir/"Mystery.mp4");
  fs::copy_file(video,dir/"Home.1999.mp4");
  fs::copy_file("tests/organizer-tone.mp3",dir/"07.mp3");
  assert(!symlink(episode.c_str(),(dir/"Linked.2001.mp4").c_str()));
  BNode tagged((dir/episode).c_str());
  assert(tagged.WriteAttr("Listi:MediaGroup",B_STRING_TYPE,0,"Manual",7)==7);
  assert(tagged.WriteAttr("Other:Tag",B_STRING_TYPE,0,"mine",5)==5);
  struct stat home{};
  assert(!lstat(dir.c_str(),&home));
  auto preview=[&](OrganizeScope scope){ return PreviewOrganizer(dir,home.st_dev,home.st_ino,scope); };
  auto all=preview(OrganizeScope::All);
  assert(all.rows.size()==6 && OrganizerConflict(all).empty());
  assert(preview(OrganizeScope::Movies).rows.size()==1);
  fs::copy_file(video,dir/"Island.S02E03.mkv");
  auto ambiguous=preview(OrganizeScope::Series);
  for (const auto& row:ambiguous.rows)
    assert(row.source != side && row.source != vtt && row.source != ass);
  fs::remove(dir/"Island.S02E03.mkv");
  auto plan=preview(OrganizeScope::Series);
  assert(plan.rows.size()==4 && Contents(dir/side)=="captions" && !fs::exists(dir/"Island - Season 02"));
  std::ofstream(dir/side,std::ios::app)<<"!";
  std::vector<std::string> results;
  bool stale=false;
  try { ApplyOrganizer(plan,false,results); } catch(const std::runtime_error&) { stale=true; }
  assert(stale && results.empty() && !fs::exists(dir/"Island - Season 02"));
  const auto group=dir/"Island - Season 02";
  fs::create_directory(group);
  const auto taken=group/"Island - S02E03.mp4";
  std::ofstream(taken)<<"existing";
  plan=preview(OrganizeScope::Series);
  assert(!OrganizerConflict(plan).empty());
  bool collision=false;
  try { ApplyOrganizer(plan,false,results); } catch(const std::runtime_error&) { collision=true; }
  assert(collision && results.empty() && Contents(taken)=="existing");
  fs::remove(taken);
  auto* window=OpenMediaOrganizer(dir,home.st_dev,home.st_ino,OrganizeScope::All);
  Wait([&]{return Text(window,"North - Harbour") && Text(window,"Manual");});
  Click(window,"apply");
  Wait([&]{return Text(window,"Complete.");});
  BString attr;
  BNode mp3((dir/"07.mp3").c_str());
  assert(mp3.ReadAttrString("Listi:MediaGroup",&attr)==B_OK && attr=="North - Harbour");
  assert(tagged.ReadAttrString("Listi:MediaGroup",&attr)==B_OK && attr=="Manual");
  assert(tagged.ReadAttrString("Other:Tag",&attr)==B_OK && attr=="mine");
  Close(window);
  window=OpenMediaOrganizer(dir,home.st_dev,home.st_ino,OrganizeScope::Series);
  Wait([&]{return Text(window,"existing");});
  {
    BAutolock lock(window);
    auto* field=dynamic_cast<BMenuField*>(window->FindView("method"));
    assert(static_cast<BInvoker*>(field->Menu()->ItemAt(1))->Invoke()==B_OK);
  }
  Wait([&]{return Text(window,"Island - S02E03.nb-NO.srt");});
  assert(Contents(dir/episode)==Contents(video) && Contents(dir/side)=="captions!");
  auto trash=TrashDirectory((dir/episode).string(),true);
  auto before=preview(OrganizeScope::Series);
  Click(window,"apply");
  Wait([&]{return Text(window,"Complete.");});
  Close(window);
  assert(!fs::exists(dir/episode) && !fs::exists(dir/side));
  assert(Contents(taken)==Contents(video) && Contents(group/"Island - S02E03.nb-NO.srt")=="captions!");
  assert(!fs::exists(dir/vtt) && Contents(group/"Island - S02E03.en.vtt") == vttText);
  assert(!fs::exists(dir/ass) && Contents(group/"Island - S02E03.ASS") == assText);
  assert(Contents(dir/"Mystery.mp4")==Contents(video) && Contents(dir/"general.srt")=="unrelated");
  assert(Contents(dir/"07.mp3")==Contents("tests/organizer-tone.mp3"));
  for (const auto& row:before.rows) {
    bool found=false;
    for (const auto& file:fs::directory_iterator(trash)) {
      struct stat st{};
      if (!lstat(file.path().c_str(),&st) && st.st_ino==before.members.at(row.source).st_ino &&
          st.st_dev==before.members.at(row.source).st_dev) {
        assert(RestoreFromTrash(file.path())==(dir/row.source).string());
        found=true;
        break;
      }
    }
    assert(found);
  }
  fs::remove_all(dir);
}
