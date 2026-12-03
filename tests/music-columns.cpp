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
#include <MenuField.h>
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

static void MailFixtures(const fs::path &folder) {
  fs::create_directory(folder);
  Store(folder / "later", "text/x-email");
  Store(folder / "earlier", "text/x-partial-email");
  Store(folder / "epoch", "message/rfc822");
  Store(folder / "broken", "message/rfc822");
  Store(folder / "wrong", "text/plain");
  Store(folder / "missing", "text/plain");
  Store(folder / "deceptive.eml", "text/plain");
  const int32 old = -299900000;
  const int64 later = 2538475200, zero = 0;
  BNode message((folder / "later").c_str());
  assert(message.WriteAttr("MAIL:from", B_STRING_TYPE, 0, "Arne", 4) == 4);
  assert(message.WriteAttr("MAIL:subject", B_STRING_TYPE, 0, "Ferie", 6) == 6);
  assert(message.WriteAttr("MAIL:when", B_TIME_TYPE, 0, &later, 8) == 8);
  BNode early((folder / "earlier").c_str()), epoch((folder / "epoch").c_str());
  std::string longSubject = std::string(159, 'a') + "🌍";
  longSubject.resize(4097, 'b');
  assert(early.WriteAttr("MAIL:subject", B_STRING_TYPE, 0, longSubject.data(),
                         longSubject.size()) == ssize_t(longSubject.size()));
  assert(early.WriteAttr("MAIL:when", B_TIME_TYPE, 0, &old, 4) == 4);
  assert(epoch.WriteAttr("MAIL:when", B_TIME_TYPE, 0, &zero, 8) == 8);
  BNode wrong((folder / "wrong").c_str()), broken((folder / "broken").c_str());
  assert(wrong.WriteAttr("MAIL:when", B_INT32_TYPE, 0, &old, 4) == 4);
  assert(wrong.WriteAttr("MAIL:from", B_INT32_TYPE, 0, &old, 4) == 4);
  assert(broken.WriteAttr("MAIL:when", B_TIME_TYPE, 0, &old, 2) == 2);
}
int main() {
  BApplication app("application/x-vnd.Listi-music-columns-test");
  char tmp[] = "/tmp/listi-music-columns-XXXXXX";
  assert(mkdtemp(tmp));
  const auto root = fs::canonical(tmp), music = root / "one", mixed = root / "two";
  const auto mail = root / "inbox";
  MailFixtures(mail);
  settings = root / "settings";
  for (const auto &dir : {music, mixed, settings}) fs::create_directory(dir);
  Store(music / "untitled", "audio/mpeg");
  Store(music / "incomplete", "audio/x-flac");
  Store(music / "sleeve", "image/png");
  // Portable ID3v1.1 with no stored MIME. The existing Title attribute wins
  // until the user explicitly chooses a recognition result.
  std::string id3(128, '\0');
  id3.replace(0, 3, "TAG");
  id3.replace(3, 6, "Tagged");
  id3.replace(33, 6, "Singer");
  id3.replace(63, 3, "LP1");
  id3[126] = 7;
  const auto untyped = root / "portable";
  fs::create_directory(untyped);
  std::ofstream(untyped / "legacy.mp3", std::ios::binary) << id3;
  BNode portable((untyped / "legacy.mp3").c_str());
  assert(portable.WriteAttr("Media:Title", B_STRING_TYPE, 0, "Haiku Title", 11) == 11);
  assert(portable.WriteAttr("Listi:Status", B_STRING_TYPE, 0, "In review", 10) == 10);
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
  auto ready = [&](const fs::path &folder, size_t columnsWithoutBoard) {
    for (int i = 0; i < 500; ++i) {
      assert(w->Lock());
      if (left.LocationValid() && !left.IsScanning() && left.Path() == folder &&
          right.LocationValid() && !right.IsScanning() && Rows(left).CountColumns() == int(columnsWithoutBoard + 1))
        return;
      w->Unlock();
      snooze(20000);
    }
    fprintf(stderr, "Music column timeout: %s, %zu columns\n", folder.c_str(), columnsWithoutBoard + 1);
    abort();
  };
  auto menu = [&] {
    left.FocusList();
    w->MenusBeginning();
    w->MenusEnded();
  };
  ready(music, 3);
  menu();
  assert(item->IsEnabled() && !item->IsMarked() && Rows(right).CountColumns() == 4);
  // A native artist tag need not end in NUL. Choosing it in Properties first
  // must give the same text, including when the preset reuses its column.
  AddCustom(left, "Audio:Artist");
  w->Unlock();
  ready(music, 4);
  auto *manualArtist = Row(left, "untitled");
  assert(manualArtist && Cell(manualArtist, 3) == "Musician");
  menu();
  assert(static_cast<BInvoker *>(item)->Invoke() == B_OK);
  w->Unlock();
  ready(music, 7);
  manualArtist = Row(left, "untitled");
  assert(manualArtist && Cell(manualArtist, 3) == "Musician" && Cell(manualArtist, 4).empty() && Cell(manualArtist, 5) == "Record");
  BMessage clear(kClearAttributeColumns);
  left.MessageReceived(&clear);
  w->Unlock();
  ready(music, 3);
  AddCustom(left, "User:Score");
  w->Unlock();
  ready(music, 4);
  auto *custom = Rows(left).ColumnAt(3);
  custom->SetWidth(205);
  Rows(left).SetSortColumn(custom, false, false);
  menu();
  assert(item->IsEnabled() && static_cast<BInvoker *>(item)->Invoke() == B_OK);
  w->Unlock();
  ready(music, 8);
  menu();
  assert(item->IsMarked() && Rows(right).CountColumns() == 4);
  for (int i = 0; i < 4; ++i) {
    const char *names[] = {"Artist", "Title", "Album", "Track"};
    BString title;
    Rows(left).ColumnAt(4 + i)->GetColumnName(&title);
    assert(title == names[i]);
  }
  auto *tagged = Row(left, "untitled"), *missing = Row(left, "incomplete");
  assert(tagged && missing && Cell(tagged, 4) == "Musician" && Cell(tagged, 5).empty() && Cell(tagged, 6) == "Record" &&
         Cell(tagged, 7) == "12" && Cell(missing, 4).empty() && Cell(missing, 5).empty() &&
         Cell(missing, 6).empty() && Cell(missing, 7).empty());
  assert(static_cast<BInvoker *>(item)->Invoke() == B_OK);
  w->Unlock();
  ready(music, 4);
  assert(Rows(left).ColumnAt(3) == custom && custom->Width() == 205 &&
         left.Sorting().column == 3 && !left.Sorting().ascending);
  menu();
  BMessage old(*item->Message());
  assert(static_cast<BInvoker *>(item)->Invoke() == B_OK);
  w->Unlock();
  ready(music, 8);
  left.Navigate(mixed.c_str());
  w->Unlock();
  ready(mixed, 4);
  menu();
  assert(!item->IsEnabled() && !item->IsMarked());
  left.Navigate(music.c_str());
  w->Unlock();
  ready(music, 4);
  w->MessageReceived(&old);
  assert(!left.IsScanning() && Rows(left).CountColumns() == 5);
  left.Navigate(mail.c_str());
  w->Unlock();
  ready(mail, 4);
  menu();
  auto *mailItem = bar->FindItem(kMailColumns);
  assert(mailItem && std::string(mailItem->Menu()->Name()) == "View" && mailItem->IsEnabled() &&
         !mailItem->IsMarked() && !item->IsEnabled());
  BMessage oldMail(*mailItem->Message());
  assert(static_cast<BInvoker *>(mailItem)->Invoke() == B_OK);
  w->Unlock();
  ready(mail, 7);
  const auto from = Row(left, "later");
  assert(from && Cell(from, 4) == "Arne" && Cell(from, 5) == "Ferie" &&
         Cell(from, 6).substr(0, 4) == "2050");
  const auto early = Row(left, "earlier"), epoch = Row(left, "epoch");
  assert(early && epoch && Cell(early, 6).substr(0, 3) == "196" && !Cell(epoch, 6).empty());
  assert(Cell(early, 5) == std::string(159, 'a') + "…");
  auto *dateColumn = Rows(left).ColumnAt(6);
  assert(dateColumn->CompareFields(early->GetField(6), epoch->GetField(6)) < 0 &&
         dateColumn->CompareFields(epoch->GetField(6), from->GetField(6)) < 0);
  for (const char *name : {"wrong", "broken", "missing"}) {
    auto *row = Row(left, name);
    assert(row && Cell(row, 4).empty() && Cell(row, 5).empty() && Cell(row, 6).empty());
    assert(dateColumn->CompareFields(row->GetField(6), early->GetField(6)) < 0);
  }
  assert(Rows(right).CountColumns() == 4 && Rows(left).ColumnAt(3) == custom && custom->Width() == 205);
  left.Navigate(music.c_str());
  w->Unlock();
  ready(music, 4);
  menu();
  w->MessageReceived(&oldMail);
  assert(!mailItem->IsEnabled() && item->IsEnabled() && left.Sorting().column == 3 &&
         !left.Sorting().ascending && !left.IsScanning() && Rows(left).CountColumns() == 5);
  puts("PASS native and RFC822 mail suggestion, typed sender/subject, 32/64-bit TIME, blank invalid dates, signed chronological ordering, independent layouts");
  AddCustom(left, "User:Year");
  w->Unlock();
  ready(music, 5);
  AddCustom(left, "User:Comment");
  w->Unlock();
  ready(music, 6);
  AddCustom(left, "User:Source");
  w->Unlock();
  ready(music, 7);
  menu();
  assert(item->IsEnabled() && Rows(left).ColumnAt(3) == custom);
  left.Navigate(untyped.c_str());
  w->Unlock();
  ready(untyped, 7);
  auto *paneView = static_cast<BMenuField *>(left.FindView("display mode"));
  auto *paneMusic = paneView->Menu()->FindItem(kMusicColumns);
  assert(paneMusic && paneMusic->IsEnabled() && static_cast<BInvoker *>(paneMusic)->Invoke() == B_OK);
  w->Unlock();
  ready(untyped, 11);
  auto portableRow = Row(left, "legacy.mp3");
  assert(portableRow && Cell(portableRow, 7) == "Singer" && Cell(portableRow, 8) == "Haiku Title" &&
         Cell(portableRow, 9) == "LP1" && Cell(portableRow, 10) == "7");
  BString heading;
  Rows(left).ColumnAt(11)->GetColumnName(&heading);
  assert(heading == "Board status" && Cell(portableRow, 11) == "In review");
  puts("PASS four custom columns, four music fields and the saved board status coexist");
  assert(paneMusic->IsMarked() && Rows(left).ColumnAt(3) == custom && Rows(right).CountColumns() == 4);
  std::ifstream readback(untyped / "legacy.mp3", std::ios::binary);
  assert(std::string(std::istreambuf_iterator<char>(readback), {}) == id3);
  char titleBack[11];
  assert(portable.ReadAttr("Media:Title", B_STRING_TYPE, 0, titleBack, sizeof(titleBack)) == 11);
  assert(std::string(titleBack, sizeof(titleBack)) == "Haiku Title");
  w->Quit();
  assert(fs::file_size(music / "untitled") == 15);
  int32 after = 0;
  assert(track.ReadAttr("Audio:Track", B_INT32_TYPE, 0, &after, sizeof(after)) == sizeof(after) &&
         after == number);
  fs::remove_all(root);
  puts("PASS explicit music menu, canonical cells and blanks, strict majority, stale action, pane-local layout and manual sort/width");
}
