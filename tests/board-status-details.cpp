// SPDX-License-Identifier: MIT
// Native pane, renderer and file menu. Intercept only the modal menu choice so
// the negative cases can replace the file or switch pane while the menu is up.
#include "BoardStatus.h"
#include "MainWindow.h"
#include "Pane.h"
#include "PaneContextMenu.h"
#include "PanelTools.h"
#include "SavedPlaces.h"
#include "SavedSearches.h"
#include <Application.h>
#include <fs_attr.h>
#include <ColumnListView.h>
#include <ColumnTypes.h>
#include <MenuItem.h>
#include <PopUpMenu.h>
#include <Window.h>
#include <cassert>
#include <filesystem>
#include <fstream>
#include <functional>
#include <unistd.h>
namespace fs = std::filesystem;
static std::function<BMenuItem *(BPopUpMenu &)> choose;
extern "C" BMenuItem *__wrap__ZN10BPopUpMenu2GoE6BPointbbb(
    BPopUpMenu *menu, BPoint, bool, bool, bool) {
  assert(std::string(menu->Name()) == "File actions");
  return choose(*menu);
}
static std::string cell(Pane &pane, const std::string &name) {
  auto list = static_cast<BColumnListView *>(pane.FindView("files"));
  for (int i = 0; i < list->CountRows(); ++i) {
    auto row = list->RowAt(i);
    if (static_cast<BStringField *>(row->GetField(0))->String() == name)
      return static_cast<BStringField *>(row->GetField(3))->String();
  }
  throw std::runtime_error("Missing Details row: " + name);
}
int main() {
  BApplication app("application/x-vnd.Listi-BoardStatusTest");
  char dir[] = "/boot/home/board-status-XXXXXX";
  assert(mkdtemp(dir));
  const fs::path folder(dir), article = folder/"Article", other = folder/"Other";
  std::ofstream(article) << "original";
  std::ofstream(other) << "control";
  BNode control(other.c_str());
  assert(control.WriteAttr(Listi::kBoardStatus, B_STRING_TYPE, 0, "foreign", 8) == 8);
  Preferences prefs;
  prefs.workspace = Workspace::tviskipt;
  prefs.SetPaneMode(0, 0);
  BrowserRequest request;
  request.path = dir;
  auto w = CreateMainWindow(prefs, {}, {}, false, {}, false, request);
  auto &left = static_cast<Listi::PanelTools *>(w->FindView("first panel tools"))->Files();
  auto &right = static_cast<Listi::PanelTools *>(w->FindView("second panel tools"))->Files();
  w->Show();
  auto ready = [&] {
    for (int n = 0; n < 500; ++n) {
      assert(w->Lock());
      if (left.LocationValid() && !left.IsScanning() && left.Path() == folder) return;
      w->Unlock();
      snooze(20000);
    }
    abort();
  };
  ready();
  assert(cell(left, "Article") == "Draft" && cell(left, "Other") == "Unrecognized");
  BMessage context;
  context.AddPoint("screen", BPoint(10, 10));
  auto menu = [&] {
    Listi::RunPaneContextMenu(context, left, right, 0, false, true, false, {}, false);
  };
  left.SetSource(true);
  choose = [](auto &m) { assert(!m.FindItem("Set board status")); return nullptr; };
  assert(left.MatchPattern("*", true) == 2);
  menu();
  assert(left.MatchPattern("Other", true) == 1);
  menu();
  assert(left.MatchPattern("Article", true) == 1);
  choose = [](auto &m) { auto item = m.FindItem("In review"); assert(item); return item; };
  menu();
  w->Unlock();
  ready();
  assert(cell(left, "Article") == "In review");
  assert(left.MatchPattern("Article", true) == 1);
  auto rejected = [&] {
    try { menu(); } catch (const std::runtime_error &) { return true; }
    return false;
  };
  choose = [&](auto &m) { left.SetSource(false); return m.FindItem("Done"); };
  assert(rejected());
  left.SetSource(true);
  choose = [&](auto &m) {
    fs::rename(article, folder/"moved");
    std::ofstream(article) << "replacement";
    return m.FindItem("Done");
  };
  assert(rejected());
  BNode replacement(article.c_str()), moved((folder/"moved").c_str());
  attr_info info;
  assert(replacement.GetAttrInfo(Listi::kBoardStatus, &info) == B_ENTRY_NOT_FOUND);
  char value[16];
  assert(moved.ReadAttr(Listi::kBoardStatus, B_STRING_TYPE, 0, value, sizeof(value)) == 10);
  assert(std::string(value) == "In review");
  assert(control.ReadAttr(Listi::kBoardStatus, B_STRING_TYPE, 0, value, sizeof(value)) == 8);
  assert(std::string(value) == "foreign");
  w->Quit();
  fs::remove_all(folder);
  puts("PASS Details cells, single-file menu, multi-selection, unknown value, changed pane and replaced file");
}
