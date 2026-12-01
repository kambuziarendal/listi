// SPDX-License-Identifier: MIT
#include "MainWindow.h"
#include "Pane.h"
#include "PanelTools.h"
#include "PropertiesWindow.h"
#include "SavedSearches.h"
#include <Application.h>
#include <ColumnListView.h>
#include <ColumnTypes.h>
#include <MenuBar.h>
#include <MenuItem.h>
#include <NodeInfo.h>
#include <Window.h>
#include <cassert>
#include <filesystem>
#include <fstream>
#include <unistd.h>

namespace fs = std::filesystem;
static fs::path settings;
extern "C" BString __wrap__Z12SettingsPathPKc(const char *name) {
  return (settings / name).c_str();
}

static void Store(const fs::path &path, const char *mime) {
  std::ofstream(path) << "fixture payload";
  BNode node(path.c_str());
  assert(BNodeInfo(&node).SetType(mime) == B_OK);
}

static BColumnListView &Rows(Pane &pane) {
  return *static_cast<BColumnListView *>(pane.FindView("files"));
}

static std::string Cell(BRow *row, int index) {
  return static_cast<BStringField *>(row->GetField(index))->String();
}

static BRow *Row(Pane &pane, const char *name) {
  auto &list = Rows(pane);
  for (int i = 0; i < list.CountRows(); ++i)
    if (Cell(list.RowAt(i), 0) == name) return list.RowAt(i);
  return nullptr;
}

static void AddCustom(Pane &pane, const char *key) {
  BMessage add(kShowAttributeColumn);
  add.AddString("attribute", key);
  pane.MessageReceived(&add);
}

int main() {
  BApplication app("application/x-vnd.Listi-music-columns-test");
  char tmp[] = "/tmp/listi-music-columns-XXXXXX";
  assert(mkdtemp(tmp));
  const auto root = fs::canonical(tmp), music = root / "one", mixed = root / "two";
  settings = root / "settings";
  for (const auto &dir : {music, mixed, settings}) fs::create_directory(dir);
  Store(music / "untitled", "audio/mpeg");
  Store(music / "incomplete", "audio/x-flac");
  Store(music / "sleeve", "image/png");
  Store(mixed / "has audio", "audio/mpeg");
  Store(mixed / "fake.mp3", "text/plain");

  BNode track((music / "untitled").c_str()), incomplete((music / "incomplete").c_str());
  const int32 number = 12;
  assert(track.WriteAttr("Audio:Track", B_INT32_TYPE, 0, &number, sizeof(number)) == sizeof(number));
  assert(track.WriteAttr("Audio:Artist", B_STRING_TYPE, 0, "Musician", 8) == 8);
  assert(track.WriteAttr("Audio:Album", B_STRING_TYPE, 0, "Record", 7) == 7);
  assert(incomplete.WriteAttr("Audio:Track", B_STRING_TYPE, 0, "oops", 5) == 5);

  Preferences prefs;
  prefs.workspace = Workspace::tviskipt;
  BrowserRequest request;
  request.localLayout = true;
  auto *w = CreateMainWindow(prefs, {}, {}, false, {}, false, request);
  auto &left = static_cast<Listi::PanelTools *>(w->FindView("first panel tools"))->Files();
  auto &right = static_cast<Listi::PanelTools *>(w->FindView("second panel tools"))->Files();
  auto *bar = static_cast<BMenuBar *>(w->FindView("menu"));
  auto *item = bar->FindItem(kMusicColumns);
  assert(item && std::string(item->Menu()->Name()) == "View");
  left.Navigate(music.c_str());
  right.Navigate(mixed.c_str());
  w->Show();

  // Each wait returns with the window locked and the complete scan on screen.
  auto ready = [&](const fs::path &folder, size_t columns) {
    for (int i = 0; i < 500; ++i) {
      assert(w->Lock());
      if (left.LocationValid() && !left.IsScanning() && left.Path() == folder &&
          right.LocationValid() && !right.IsScanning() && Rows(left).CountColumns() == int(columns))
        return;
      w->Unlock();
      snooze(20000);
    }
    fprintf(stderr, "Music column timeout: %s, %zu columns\n", folder.c_str(), columns);
    abort();
  };
  auto menu = [&] {
    left.FocusList();
    w->MenusBeginning();
    w->MenusEnded();
  };
  ready(music, 3);
  menu();
  assert(item->IsEnabled() && !item->IsMarked() && Rows(right).CountColumns() == 3);
  AddCustom(left, "User:Score");
  w->Unlock();
  ready(music, 4);
  auto *custom = Rows(left).ColumnAt(3);
  custom->SetWidth(205);
  Rows(left).SetSortColumn(custom, false, false);
  menu();
  assert(item->IsEnabled() && static_cast<BInvoker *>(item)->Invoke() == B_OK);
  w->Unlock();
  ready(music, 7);
  menu();
  assert(item->IsMarked() && Rows(right).CountColumns() == 3);
  for (int i = 0; i < 3; ++i) {
    const char *names[] = {"Artist", "Album", "Track"};
    BString title;
    Rows(left).ColumnAt(4 + i)->GetColumnName(&title);
    assert(title == names[i]);
  }
  auto *tagged = Row(left, "untitled"), *missing = Row(left, "incomplete");
  assert(tagged && missing && Cell(tagged, 4) == "Musician" && Cell(tagged, 5) == "Record" &&
         Cell(tagged, 6) == "12" && Cell(missing, 4).empty() && Cell(missing, 5).empty() &&
         Cell(missing, 6).empty());
  assert(static_cast<BInvoker *>(item)->Invoke() == B_OK);
  w->Unlock();
  ready(music, 4);
  assert(Rows(left).ColumnAt(3) == custom && custom->Width() == 205 &&
         left.Sorting().column == 3 && !left.Sorting().ascending);
  menu();
  BMessage old(*item->Message());
  assert(static_cast<BInvoker *>(item)->Invoke() == B_OK);
  w->Unlock();
  ready(music, 7);
  left.Navigate(mixed.c_str());
  w->Unlock();
  ready(mixed, 4);
  menu();
  assert(!item->IsEnabled() && !item->IsMarked());
  left.Navigate(music.c_str());
  w->Unlock();
  ready(music, 4);
  w->MessageReceived(&old);
  assert(!left.IsScanning() && Rows(left).CountColumns() == 4);
  AddCustom(left, "User:Year");
  w->Unlock();
  ready(music, 5);
  menu();
  assert(!item->IsEnabled() && Rows(left).ColumnAt(3) == custom);
  w->Quit();
  assert(fs::file_size(music / "untitled") == 15);
  int32 after = 0;
  assert(track.ReadAttr("Audio:Track", B_INT32_TYPE, 0, &after, sizeof(after)) == sizeof(after) &&
         after == number);
  fs::remove_all(root);
  puts("PASS explicit music menu, canonical cells and blanks, strict majority, stale action, pane-local layout and manual sort/width");
}
