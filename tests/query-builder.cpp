// SPDX-License-Identifier: MIT
#include "Common.h"
#include "MainWindow.h"
#include "PanelTools.h"
#include "Pane.h"
#include "SavedPlaces.h"
#include "SavedSearches.h"
#include "SearchResultsView.h"
#include <Application.h>
#include <Button.h>
#include <ColumnTypes.h>
#include <MenuBar.h>
#include <MenuField.h>
#include <MenuItem.h>
#include <NodeInfo.h>
#include <StringView.h>
#include <TextControl.h>
#include <Window.h>
#include <cassert>
#include <ctime>
#include <filesystem>
#include <fcntl.h>
#include <map>
#include <set>
#include <unistd.h>

namespace fs = std::filesystem;
struct File {
  const char *type;
  off_t bytes;
  time_t modified;
};
int main() {
  BApplication app("application/x-vnd.Listi-query-builder-test");
  char temp[] = "/boot/home/Listi-query-builder-XXXXXX";
  assert(mkdtemp(temp));
  const fs::path root(temp);
  const time_t now = time(nullptr);
  struct tm calendar {};
  assert(localtime_r(&now, &calendar));
  const int year = calendar.tm_year + 1899;
  auto jan1 = [](int year) {
    struct tm date {};
    date.tm_year = year - 1900;
    date.tm_mday = 1;
    date.tm_isdst = -1;
    return mktime(&date);
  };
  const auto first = jan1(year), end = jan1(year + 1);
  const std::map<std::string, File> files{
      {"first.bin", {"image/png", 5000001, first}},
      {"same-but-no-extension", {"image/png", 5000001, first}},
      {"last", {"image/jpeg", 5000002, end - 1}},
      {"too-early", {"image/png", 5000001, first - 1}},
      {"too-late", {"image/png", 5000001, end}},
      {"equal", {"image/png", 5000000, first}},
      {"smaller", {"image/png", 4999999, first}},
      {"wrong.jpg", {"audio/mpeg", 5000001, first}},
      {"edited", {"audio/mpeg", 1000001, end - 1}}};
  for (const auto &[name, file] : files) {
    auto path = root / name;
    int fd = open(path.c_str(), O_CREAT | O_EXCL | O_WRONLY, 0600);
    assert(fd >= 0 && ftruncate(fd, file.bytes) == 0 && close(fd) == 0);
    BNode node(path.c_str());
    BNodeInfo info(&node);
    assert(info.SetType(file.type) == B_OK);
    timespec times[2]{{now, 0}, {file.modified, 0}};
    assert(utimensat(AT_FDCWD, path.c_str(), times, 0) == 0);
  }
  const auto unknown = root / "untyped.jpg";
  int empty = open(unknown.c_str(), O_CREAT | O_EXCL | O_RDWR, 0600);
  assert(empty >= 0 && close(empty) == 0);
  BNode untyped(unknown.c_str());
  untyped.RemoveAttr("BEOS:TYPE");
  Preferences prefs;
  prefs.workspace = Workspace::tviskipt;
  BrowserRequest request;
  request.path = temp;
  auto browser = CreateMainWindow(prefs, {}, {}, false, {}, false, request);
  browser->Show();
  assert(browser->Lock());
  auto menu = static_cast<BMenuBar *>(browser->FindView("menu"));
  auto find = menu->FindItem(kSearch);
  assert(find && find->IsEnabled() && static_cast<BInvoker *>(find)->Invoke() == B_OK);
  browser->Unlock();
  BWindow *window = nullptr;
  for (int i = 0; !window && i < 500; ++i) {
    for (int j = 0; j < app.CountWindows(); ++j) {
      auto w = app.WindowAt(j);
      if (w && !strcmp(w->Title(), "Listi: Find files")) window = w;
    }
    if (!window) snooze(10000);
  }
  assert(window && window->Lock());
  auto field = [&](const char *name) { return dynamic_cast<BTextControl *>(window->FindView(name)); };
  auto button = [&](const char *name) { return dynamic_cast<BButton *>(window->FindView(name)); };
  auto label = [&](const char *name) { return dynamic_cast<BStringView *>(window->FindView(name))->Text(); };
  auto results = dynamic_cast<Listi::SearchResultsView *>(window->FindView("search results"));
  auto names = [&] {
    std::set<std::string> all;
    for (int i = 0; i < results->CountRows(); ++i)
      all.insert(static_cast<BStringField *>(results->RowAt(i)->GetField(0))->String());
    return all;
  };
  auto wait = [&](const char *step, auto condition) {
    for (int i = 0; !condition() && i < 600; ++i) {
      window->Unlock();
      snooze(10000);
      assert(window->Lock());
    }
    if (!condition()) {
      fprintf(stderr, "%s: %s; %s; expression=%s; root=%s\n", step, label("search status"),
              label("query builder status"), field("search expression")->Text(), field("search scope")->Text());
      abort();
    }
  };
  assert(results && root == field("search scope")->Text());
  auto section = dynamic_cast<BMenuField *>(window->FindView("search section"))->Menu();
  auto builder = [&] {
    auto choice = section->FindItem("Query builder");
    assert(choice && static_cast<BInvoker *>(choice)->Invoke() == B_OK);
    wait("builder visible", [&] { return !field("query MIME")->IsHidden(); });
  };
  auto invoke = [&](const char *name) {
    auto control = button(name);
    assert(control && control->IsEnabled() && control->Invoke() == B_OK);
  };
  auto preview = [&](std::set<std::string> expected) {
    invoke("preview built query");
    wait("exact read-only result set", [&] {
      return field("query phrase")->IsHidden() && strstr(label("search status"), "Complete snapshot") &&
             names() == expected && results->CountRows() == int(expected.size());
    });
  };
  builder();
  invoke("review phrase");
  wait("reviewed", [&] { return button("preview built query")->IsEnabled(); });
  assert(field("query from")->Text() == std::to_string(year) + "-01-01" &&
         field("query through")->Text() == std::to_string(year) + "-12-31" &&
         !strcmp(field("query MIME")->Text(), "image/*") && !strcmp(field("query threshold")->Text(), "5"));
  assert(!results->CountRows());
  preview({"first.bin", "same-but-no-extension", "last"});
  builder();
  field("query MIME")->SetText("audio/*");
  field("query threshold")->SetText("1");
  field("query from")->SetText((std::to_string(year) + "-12-31").c_str());
  preview({"edited"});
  builder();
  field("query phrase")->SetText("images maybe sometime");
  invoke("review phrase");
  wait("unsupported does not run", [&] {
    return strstr(label("query builder status"), "Unsupported") && !button("preview built query")->IsEnabled();
  });
  assert(!field("query phrase")->IsHidden() && names() == std::set<std::string>{"edited"});
  assert(static_cast<BInvoker *>(section->FindItem("Results"))->Invoke() == B_OK);
  wait("result controls", [&] { return field("query phrase")->IsHidden(); });
  auto similar = [&](const char *leaf) {
    window->Unlock();
    assert(browser->Lock());
    auto panel = dynamic_cast<Listi::PanelTools *>(browser->FindView("first panel tools"));
    assert(panel && panel->Files().MatchPattern(leaf, true) == 1);
    browser->MenusBeginning();
    auto action = menu->FindItem(kFindSimilar);
    assert(action && action->IsEnabled() && static_cast<BInvoker *>(action)->Invoke() == B_OK);
    browser->MenusEnded();
    browser->Unlock();
    assert(window->Lock());
    wait("Find similar files opens a draft", [&] {
      return !field("query MIME")->IsHidden() && strstr(label("search status"), leaf) &&
             button("preview built query")->IsEnabled();
    });
    assert(!results->CountRows() && !*field("search expression")->Text());
    assert(root == field("search scope")->Text());
  };
  similar("first.bin");
  assert(!strcmp(field("query MIME")->Text(), "image/png") &&
         !strcmp(field("query threshold")->Text(), "5000001") &&
         field("query from")->Text() == std::to_string(year) + "-01-01" &&
         !strcmp(field("query through")->Text(), field("query from")->Text()));
  preview({"first.bin", "same-but-no-extension"});
  builder();
  field("query MIME")->SetText("audio/mpeg");
  preview({"wrong.jpg"});
  similar("untyped.jpg");
  assert(!*field("query MIME")->Text() && !strcmp(field("query threshold")->Text(), "0"));
  assert(strstr(label("query builder status"), "MIME type unknown"));
  invoke("discard similar");
  wait("discarded without a search", [&] {
    return field("query MIME")->IsHidden() && strstr(label("search status"), "Suggestion discarded");
  });
  assert(!results->CountRows() && !*field("search expression")->Text());
  window->Quit();
  puts("PASS Listi > Find similar files: selected stored MIME, exact bytes and local day, two exact matches, edited MIME, untyped .jpg omitted and discarded without searching.");
  assert(browser->Lock());
  browser->Quit();
  prefs.workspace = Workspace::smidja;
  browser = CreateMainWindow(prefs, {}, {}, false, {}, false, request);
  browser->Show();
  assert(browser->Lock());
  auto panel = dynamic_cast<Listi::PanelTools *>(browser->FindView("first panel tools"));
  assert(panel);
  for (int i = 0; panel->Files().IsScanning() && i < 600; ++i) {
    browser->Unlock();
    snooze(10000);
    assert(browser->Lock());
  }
  assert(panel->Files().MatchPattern("first.bin", true) == 1);
  BMessage openSimilar(kFindSimilar);
  browser->MessageReceived(&openSimilar);
  assert(panel->Current() == Listi::PanelPage::Search);
  auto view = panel->Page(Listi::PanelPage::Search);
  auto mime = dynamic_cast<BTextControl *>(view->FindView("query MIME"));
  for (int i = 0; mime->IsHidden() && i < 600; ++i) {
    browser->Unlock();
    snooze(10000);
    assert(browser->Lock());
  }
  assert(!mime->IsHidden() && !strcmp(mime->Text(), "image/png"));
  assert(!dynamic_cast<Listi::SearchResultsView *>(view->FindView("search results"))->CountRows());
  browser->Quit();
  puts("PASS Smiðja: selected file opened the editable draft in the embedded search without running.");
  for (const auto &[name, file] : files) {
    struct stat st;
    assert(!stat((root / name).c_str(), &st) && st.st_size == file.bytes && st.st_mtime == file.modified);
  }
  fs::remove_all(root);
  puts("PASS Find files > Query builder: editable local calendar year, strict decimal MB, indexed MIME not extension, exact date boundaries, edited criteria, unsupported phrase rejected without a new search");
}
