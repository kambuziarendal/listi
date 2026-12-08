// SPDX-License-Identifier: MIT
// Native pane, renderer and file menu. Intercept only the modal menu choice so
// the negative cases can replace the file or switch pane while the menu is up.
#include "BoardStatus.h"
#include "MainWindow.h"
#include "Pane.h"
#include "PaneContextMenu.h"
#include "PanelTools.h"
#include "PropertiesWindow.h"
#include "SavedPlaces.h"
#include "SavedSearches.h"
#include <Application.h>
#include <fs_attr.h>
#include <ColumnListView.h>
#include <ColumnTypes.h>
#include <MessageFilter.h>
#include <MenuItem.h>
#include <PopUpMenu.h>
#include <Window.h>
#include <ScrollBar.h>
#include <cassert>
#include <cstring>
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
// Inspect the live window on its looper, before a real batch and again
// after the rows arrive but before the completion message is handled.
class LoadingProbe : public BMessageFilter {
public:
  LoadingProbe(BColumnListView &view, BScrollBar &bar)
      : BMessageFilter(B_ANY_DELIVERY, B_ANY_SOURCE), list(view), horizontal(bar) {}
  bool sawBatch = false, sawCompletion = false;
  void CheckLayout() {
    assert(list.CountColumns() == 4 && !list.ColumnAt(3)->IsVisible());
    float high;
    horizontal.GetRange(nullptr, &high);
    assert(high == 0 && horizontal.IsHidden(&horizontal));
  }
  filter_result Filter(BMessage *message, BHandler **) override {
    if (message->what == kRows || message->what == kScanDone) {
      CheckLayout();
      if (message->what == kRows) sawBatch = true;
      else if (sawBatch && list.CountRows() > 0) sawCompletion = true;
    }
    return B_DISPATCH_MESSAGE;
  }
private:
  BColumnListView &list;
  BScrollBar &horizontal;
};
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
  auto ready = [&](const fs::path &expected) {
    for (int n = 0; n < 500; ++n) {
      assert(w->Lock());
      if (left.LocationValid() && !left.IsScanning() && left.Path() == expected) return;
      w->Unlock();
      snooze(20000);
    }
    abort();
  };
  ready(folder);
  assert(cell(left, "Article").empty() && cell(left, "Other") == "Unrecognized");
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
  BNode selectedArticle(article.c_str());
  attr_info info;
  assert(selectedArticle.GetAttrInfo(Listi::kBoardStatus, &info) == B_ENTRY_NOT_FOUND);
  choose = [](auto &m) -> BMenuItem * {
    for (const char *label : Listi::kBoardLanes) {
      auto *item = m.FindItem(label);
      assert(item && !item->IsMarked());
    }
    return nullptr;
  };
  menu();
  assert(selectedArticle.GetAttrInfo(Listi::kBoardStatus, &info) == B_ENTRY_NOT_FOUND);
  choose = [](auto &m) { return m.FindItem("Draft"); };
  menu();
  w->Unlock();
  ready(folder);
  char draft[6];
  assert(cell(left, "Article") == "Draft" && cell(left, "Other") == "Unrecognized");
  assert(selectedArticle.GetAttrInfo(Listi::kBoardStatus, &info) == B_OK &&
         info.type == B_STRING_TYPE && info.size == sizeof(draft));
  assert(selectedArticle.ReadAttr(Listi::kBoardStatus, B_STRING_TYPE, 0, draft, sizeof(draft)) == sizeof(draft) &&
         std::memcmp(draft, "Draft", sizeof(draft)) == 0);
  assert(left.MatchPattern("Article", true) == 1);
  choose = [](auto &m) {
    assert(m.FindItem("Draft")->IsMarked() && !m.FindItem("Done")->IsMarked());
    auto *item = m.FindItem("In review");
    assert(item && !item->IsMarked());
    return item;
  };
  menu();
  w->Unlock();
  ready(folder);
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
  assert(replacement.GetAttrInfo(Listi::kBoardStatus, &info) == B_ENTRY_NOT_FOUND);
  char value[16];
  assert(moved.ReadAttr(Listi::kBoardStatus, B_STRING_TYPE, 0, value, sizeof(value)) == 10);
  assert(std::string(value) == "In review");
  assert(control.ReadAttr(Listi::kBoardStatus, B_STRING_TYPE, 0, value, sizeof(value)) == 8);
  assert(std::string(value) == "foreign");
  // Check actual native column widths and scrollbar range, not just cell text.
  const fs::path plain = folder/"plain", file = plain/"note";
  fs::create_directory(plain);
  std::ofstream(file) << "untagged";
  BNode note(file.c_str());
  auto *list = static_cast<BColumnListView *>(left.FindView("files"));
  auto *bar = static_cast<BScrollBar *>(list->FindView("horizontal_scroll_bar"));
  assert(list->CountColumns() == 4 && list->ColumnAt(3)->IsVisible());
  for (int i = 0; i < 3; ++i)
    list->ColumnAt(i)->SetWidth(list->ColumnAt(i)->MinWidth());
  auto *probe = new LoadingProbe(*list, *bar);
  left.AddFilter(probe);
  left.Navigate(plain.c_str());
  assert(left.IsScanning());
  probe->CheckLayout();
  w->Unlock();
  ready(plain);
  assert(probe->sawBatch && probe->sawCompletion);
  left.RemoveFilter(probe);
  delete probe;
  auto range = [&] {
    float low, high;
    bar->GetRange(&low, &high);
    assert(low == 0 && (high > 0) == !bar->IsHidden(bar));
    return high;
  };
  auto reload = [&] { left.Reload(); w->Unlock(); ready(plain); };
  assert(!list->ColumnAt(3)->IsVisible());
  assert(range() == 0);
  assert(left.MatchPattern("note", true) == 1);
  choose = [](auto &m) { auto *item = m.FindItem("Done"); assert(item); return item; };
  menu();
  w->Unlock();
  ready(plain);
  assert(list->ColumnAt(3)->IsVisible() && cell(left, "note") == "Done");
  assert(note.RemoveAttr(Listi::kBoardStatus) == B_OK);
  reload();
  assert(!list->ColumnAt(3)->IsVisible() && range() == 0);

  // Keep a legitimate scroll range from the Name column for both measurements.
  list->ColumnAt(0)->SetWidth(1200);
  reload();
  const float baseline = range();
  const float preferred = list->PreferredSize().width;
  assert(baseline > 0);
  assert(note.WriteAttr(Listi::kBoardStatus, B_STRING_TYPE, 0, "Draft", 6) == 6);
  reload();
  assert(list->ColumnAt(3)->IsVisible() && cell(left, "note") == "Draft");
  const float boardWidth = list->ColumnAt(3)->Width();
  assert(list->PreferredSize().width == preferred + boardWidth &&
         range() == baseline + boardWidth);
  const float offset = baseline + boardWidth / 2;
  bar->SetValue(offset);
  left.Reload();
  assert(left.IsScanning() && list->ColumnAt(3)->IsVisible() && bar->Value() == offset);
  w->Unlock();
  ready(plain);
  assert(list->ColumnAt(3)->IsVisible() && bar->Value() == offset);
  bar->SetValue(range());
  assert(note.RemoveAttr(Listi::kBoardStatus) == B_OK);
  reload();
  assert(!list->ColumnAt(3)->IsVisible() && list->PreferredSize().width == preferred &&
         range() == baseline && bar->Value() <= baseline);

  // An explicit column remains available even with no stored value.
  BMessage manual(kShowAttributeColumn);
  manual.AddString("attribute", Listi::kBoardStatus);
  left.MessageReceived(&manual);
  w->Unlock();
  ready(plain);
  BString title;
  assert(list->CountColumns() == 4);
  list->ColumnAt(3)->GetColumnName(&title);
  assert(list->ColumnAt(3)->IsVisible() && title == Listi::kBoardStatus && cell(left, "note").empty());
  w->Quit();
  fs::remove_all(folder);
  puts("PASS Details cells, single-file menu, multi-selection, unknown value, changed pane and replaced file");
}
