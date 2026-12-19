// SPDX-License-Identifier: MIT
#include "Common.h"
#include "MainWindow.h"
#include "PanelTools.h"
#include "Pane.h"
#include "PhotoFixture.h"
#include "PhotoCalendar.h"
#include "ImagePreview.h"
#include <Application.h>
#include <Bitmap.h>
#include <ListView.h>
#include <MenuBar.h>
#include <MenuField.h>
#include <MenuItem.h>
#include <Messenger.h>
#include <Screen.h>
#include <StringItem.h>
#include <StringView.h>
#include <Window.h>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <set>
#include <sys/stat.h>
#include <utime.h>

namespace fs = std::filesystem;
using Names = std::multiset<std::string>;
void Require(bool ok, const char *why) {
  if (!ok) throw std::runtime_error(why);
}
template<class F> void Wait(BWindow *w, const char *reason, F check) {
  for (int i = 0; i < 400; ++i) {
    w->Lock();
    const bool ok = check();
    w->Unlock();
    if (ok) return;
    snooze(25000);
  }
  throw std::runtime_error(reason);
}
std::string Bytes(const fs::path &path) {
  std::ifstream in(path, std::ios::binary);
  Require(in.good(), "fixture unreadable");
  return {std::istreambuf_iterator<char>(in), {}};
}
std::string Label(BListView *list, int32 i) {
  return static_cast<BStringItem *>(list->ItemAt(i))->Text();
}
Names Labels(BListView *list) {
  Names names;
  for (int32 i = 0; i < list->CountItems(); ++i) names.insert(Label(list,i));
  return names;
}
void Run(BApplication &app, const fs::path &root) {
  std::map<std::string,std::string> originals;
  auto photo = [&](const char *name, const char *day, bool red) {
    auto bytes = Bytes(red ? "tests/photo-calendar/red.jpg" : "tests/photo-calendar/blue.jpg");
    if (day) {
      std::string metadata(PhotoFixture::exif, sizeof(PhotoFixture::exif)-1), segment;
      metadata.replace(metadata.find("2026:01:02"),10,day);
      PhotoFixture::Segment(segment,0xe1,metadata);
      bytes.insert(2,segment);
    }
    const auto path = root / name;
    originals[name] = bytes;
    std::ofstream(path,std::ios::binary) << bytes;
    utimbuf time{946684800,946684800}; // 2000, never a calendar group.
    Require(utime(path.c_str(),&time)==0, "cannot set control mtime");
  };
  photo("a.jpg","2024:02:29",true);
  photo("b.jpg","2024:02:28",false);
  photo("c.jpg","2024:03:01",true);
  photo("d.jpg","2025:02:28",false);
  photo("bad.jpg","2025:02:29",true);
  photo("none.jpg",nullptr,false);
  fs::create_directories(root / "nested" / "deeper");
  photo("nested/deeper/a.jpg","2024:02:29",false);
  fs::create_directory_symlink(root, root / "nested" / "loop");
  fs::create_symlink(root / "a.jpg", root / "linked.jpg");
  std::ofstream(root/"not-image.txt") << "not a picture";
  auto *w=CreateMainWindow(Preferences{}, {}, {}, false, {}, false);
  BMessage layout(kWorkspace);
  layout.AddInt32("workspace", int32(Workspace::tviskipt));
  w->MessageReceived(&layout);
  auto &pane=dynamic_cast<Listi::PanelTools *>(w->FindView("first panel tools"))->Files();
  w->Show();
  auto calendarTitle = [](uint32 command) {
    return command == kPhotoCalendarRecursive
        ? "Photo calendar including subfolders" : "Photo calendar";
  };
  auto openCalendar = [&](const fs::path &folder, const char *expectedStatus,
                          uint32 command = kPhotoCalendar) {
    const char *title = calendarTitle(command);
    w->Lock(); pane.Navigate(folder.c_str()); w->Unlock();
    Wait(w,title, [&] {
      if (pane.IsScanning() || pane.Path()!=folder) return false;
      pane.FocusList(); w->MenusBeginning();
      auto *item=dynamic_cast<BMenuBar *>(w->FindView("menu"))->FindItem(command);
      return item && item->IsEnabled() && static_cast<BInvoker *>(item)->Invoke()==B_OK;
    });
    BWindow *calendar=nullptr;
    Wait(w,"calendar window",[&]{
      for (int i=0;i<app.CountWindows();++i) {
        auto *win=app.WindowAt(i);
        if (win && std::string(win->Title())==title) calendar=win;
      }
      return calendar!=nullptr;
    });
    Wait(calendar, expectedStatus, [&] {
      auto *status = dynamic_cast<BStringView *>(calendar->FindView("calendar status"));
      return status && std::string(status->Text()) == expectedStatus;
    });
    std::cout << "PASS visible calendar status: " << expectedStatus << std::endl;
    return calendar;
  };
  auto *calendar = openCalendar(root, "6 images");
  calendar->Lock();
  auto *dates=dynamic_cast<BListView *>(calendar->FindView("capture dates"));
  auto *files=dynamic_cast<BListView *>(calendar->FindView("calendar images"));
  auto *preview=dynamic_cast<ImagePreview *>(calendar->FindView("inspector"));
  auto *period=dynamic_cast<BMenuField *>(calendar->FindView("calendar period"));
  calendar->Activate();
  calendar->Unlock();
  auto selectPeriod = [&](const char *mode, const std::string &expectedTitle) {
    calendar->Lock();
    auto *choice = period->Menu()->FindItem(mode);
    const bool invoked = choice && static_cast<BInvoker *>(choice)->Invoke() == B_OK;
    calendar->Unlock();
    Require(invoked, "period control");
    // Existing dates can already match. Queue a synchronous request behind
    // the period message without holding the window lock.
    BMessage title(B_GET_PROPERTY), reply;
    title.AddSpecifier("Title");
    Require(BMessenger(calendar).SendMessage(&title, &reply, 1000000, 3000000) == B_OK &&
            reply.GetString("result", "") == expectedTitle, "calendar message barrier");
  };
  auto groups=[&](const char *mode,const std::map<std::string,Names> &oracle,
                  uint32 command = kPhotoCalendar) {
    selectPeriod(mode, calendarTitle(command));
    Names groupNames;
    for (const auto &[key,members]:oracle) groupNames.insert(key);
    Wait(calendar,"wrong capture-date groups",[&]{return Labels(dates)==groupNames;});
    int32 index=0;
    for (const auto &[key,members]:oracle) {
      calendar->Lock(); dates->Select(index++); calendar->Unlock();
      auto matchesGroup = [&] {
        const int32 selected = dates->CurrentSelection();
        return selected >= 0 && Label(dates,selected) == key && Labels(files) == members;
      };
      Wait(calendar,"wrong selected date or members",matchesGroup);
      for (int32 i=0;i<int32(members.size());++i) {
        calendar->Lock(); files->Select(i); const auto name=Label(files,i); calendar->Unlock();
        const bool red=name=="a.jpg" || name=="c.jpg" || name=="bad.jpg";
        Wait(calendar,"selected photo pixels",[&]{
          if (!matchesGroup() || preview->File()!=(root/name).string()) return false;
          const auto center=preview->ConvertToScreen(BPoint(preview->Bounds().Width()/2, preview->Bounds().Height()/2));
          BRect sample(center.x-2,center.y-2,center.x+2,center.y+2);
          BBitmap *bitmap=nullptr;
          if (BScreen(calendar).GetBitmap(&bitmap,false,&sample)!=B_OK || !bitmap) return false;
          std::unique_ptr<BBitmap> image(bitmap);
          const auto *pixel=static_cast<const uint8 *>(bitmap->Bits());
          return red ? pixel[2]>190 && pixel[0]<60 : pixel[0]>185 && pixel[2]<60;
        });
        std::cout<<"PASS "<<mode<<" "<<key<<" "<<name<<" "<<(red?"red":"blue")<<" pixels\n";
      }
    }
  };
  groups("Day",{{"2024-02-28",{"b.jpg"}},{"2024-02-29",{"a.jpg"}},{"2024-03-01",{"c.jpg"}},
                {"2025-02-28",{"d.jpg"}},{"Unknown",{"bad.jpg","none.jpg"}}});
  // The last day and photo are selected. Re-choosing the already active
  // menu item must not send the browser back to the first date or photo.
  selectPeriod("Day", "Photo calendar");
  calendar->Lock();
  const bool kept = dates->CurrentSelection() >= 0 && files->CurrentSelection() >= 0 &&
                    Label(dates, dates->CurrentSelection()) == "Unknown" &&
                    Label(files, files->CurrentSelection()) == "none.jpg";
  calendar->Unlock();
  Require(kept, "reselecting Day changed the displayed photo");
  puts("PASS reselecting Day retains the selected date and photo");
  groups("Month",{{"2024-02",{"a.jpg","b.jpg"}},{"2024-03",{"c.jpg"}},{"2025-02",{"d.jpg"}},
                  {"Unknown",{"bad.jpg","none.jpg"}}});
  groups("Year",{{"2024",{"a.jpg","b.jpg","c.jpg"}},{"2025",{"d.jpg"}},{"Unknown",{"bad.jpg","none.jpg"}}});
  calendar->Lock();calendar->Quit();

  calendar = openCalendar(root, "7 images", kPhotoCalendarRecursive);
  calendar->Lock();
  dates = dynamic_cast<BListView *>(calendar->FindView("capture dates"));
  files = dynamic_cast<BListView *>(calendar->FindView("calendar images"));
  preview = dynamic_cast<ImagePreview *>(calendar->FindView("inspector"));
  period = dynamic_cast<BMenuField *>(calendar->FindView("calendar period"));
  calendar->Activate();
  calendar->Unlock();
  groups("Day",{{"2024-02-28",{"b.jpg"}},{"2024-02-29",{"a.jpg","nested/deeper/a.jpg"}},
                {"2024-03-01",{"c.jpg"}},{"2025-02-28",{"d.jpg"}},{"Unknown",{"bad.jpg","none.jpg"}}},
         kPhotoCalendarRecursive);
  calendar->Lock();calendar->Quit();
  calendar = openCalendar(root, "6 images");
  calendar->Lock();calendar->Quit();
  const auto single = root / "single", empty = root / "empty";
  fs::create_directory(single);
  fs::create_directory(empty);
  fs::copy_file(root / "a.jpg", single / "only.jpg");
  for (const auto &folder : {single, empty}) {
    auto *window = openCalendar(folder, folder == single ? "1 image" : "0 images");
    window->Lock();
    window->Quit();
  }
  for (const auto &[name,bytes]:originals) {
    struct stat st{};
    Require(Bytes(root/name)==bytes && stat((root/name).c_str(),&st)==0 && st.st_mtime==946684800,
            "photo bytes or mtime changed");
  }
  puts("PASS all source photos unchanged; non-photo and symbolic links excluded");
  w->Lock();w->Quit();
}
int main() {
  BApplication app("application/x-vnd.Listi-PhotoCalendarTest");
  char tmp[]="/tmp/listi-photo-calendar-XXXXXX";
  if (!mkdtemp(tmp)) return 1;
  try {
    Require(Listi::PhotoCalendarAvailable(), "native calendar test requires the listi_inspect add-on");
    Run(app, fs::canonical(tmp));
  }
  catch (const std::exception &error) { std::cerr<<"FAIL "<<error.what()<<std::endl;return 1; }
  fs::remove_all(tmp);
}
