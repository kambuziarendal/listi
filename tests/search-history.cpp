// SPDX-License-Identifier: MIT
#include "support/CopyReportSettings.h"
#include "ApplicationServices.h"
#include "Common.h"
#include "MainWindow.h"
#include "PanelTools.h"
#include "SavedPlaces.h"
#include "SearchHistory.h"
#include "SearchResultsView.h"
#include "SearchWindow.h"
#include <Application.h>
#include <Button.h>
#include <CheckBox.h>
#include <MenuField.h>
#include <MenuItem.h>
#include <StringView.h>
#include <TextControl.h>
#include <Window.h>
#include <cassert>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sys/wait.h>
#include <unistd.h>

namespace fs = std::filesystem;
using namespace Listi;
static fs::path folder;
extern "C" BString __wrap__Z12SettingsPathPKc(const char *name) {
  if (!strcmp(name, "Listi_search_history"))
    return (folder / "history").c_str();
  return AuditSettingsPath(name);
}

int main(int argc, char **argv) {
  char temp[] = "/tmp/listi-search-history-XXXXXX";
  if (argc == 2)
    folder = argv[1];
  else {
    assert(mkdtemp(temp));
    folder = temp;
  }
  BApplication app("application/x-vnd.Listi-history-test");
  auto messenger = OpenFileSearch({}, 0, folder.c_str(), SavedSearches().Message());
  assert(messenger.LockTarget());
  BLooper *looper = nullptr;
  messenger.Target(&looper);
  auto window = dynamic_cast<BWindow *>(looper);
  assert(window);
  auto field = [&](const char *name) {
    auto control = dynamic_cast<BTextControl *>(window->FindView(name));
    assert(control);
    return control;
  };
  auto menu = [&](const char *name) {
    return dynamic_cast<BMenuField *>(window->FindView(name))->Menu();
  };
  auto wait = [&](auto ready) {
    for (int i = 0; !ready() && i < 500; ++i) {
      window->Unlock();
      snooze(10000);
      assert(window->Lock());
    }
    assert(ready());
  };
  auto status = dynamic_cast<BStringView *>(window->FindView("search status"));
  auto recent = menu("recent searches");
  auto remember = dynamic_cast<BCheckBox *>(window->FindView("remember searches"));
  auto erase = dynamic_cast<BButton *>(window->FindView("clear search history"));
  auto start = dynamic_cast<BButton *>(window->FindView("start search"));
  auto rows = dynamic_cast<SearchResultsView *>(window->FindView("search results"));
  auto historySection = [&] {
    assert(static_cast<BInvoker *>(menu("search section")->ItemAt(2))->Invoke() == B_OK);
    wait([&] { return !remember->IsHidden(); });
  };
  historySection();
  assert(!remember->Value() && !recent->CountItems());
  if (argc == 2) {
    assert(fs::exists(folder / "history"));
    window->Quit();
    puts("PASS fresh process opens with history off and cleared");
    return 0;
  }
  const auto first = folder / "first", second = folder / "second";
  assert(fs::create_directory(first) && fs::create_directory(second));
  assert(std::ofstream(first / "alpha.txt") << "fixture");
  assert(std::ofstream(second / "beta.pdf") << "fixture");
  auto run = [&](const fs::path &path, const std::string &query, const char *extension,
                 const fs::path &also = {}) {
    field("search scope")->SetText(path.c_str());
    field("second search scope")->SetText(also.c_str());
    field("search expression")->SetText(query.c_str());
    field("file extension")->SetText(extension);
    assert(start->Invoke() == B_OK);
    wait([&] { return remember->IsHidden() && strstr(status->Text(), "Complete snapshot"); });
    historySection();
  };
  run(first, "alpha", "txt");
  assert(!fs::exists(folder / "history"));
  auto toggle = [&](bool on) {
    remember->SetValue(on);
    assert(remember->Invoke() == B_OK);
    wait([&] { return SearchHistory::Read().enabled == on; });
  };
  toggle(true);
  for (size_t i = 0; i < SearchHistory::Limit + 2; ++i)
    run(first, "filler" + std::to_string(i), "");
  run(first, "alpha", "txt");
  // Use the actual Smiðja Find files command, not a separately constructed view.
  Preferences prefs;
  prefs.workspace = Workspace::smidja;
  BrowserRequest request;
  request.path = second.string();
  auto browser = CreateMainWindow(prefs, {}, {}, false, {}, false, request);
  browser->Show();
  assert(browser->Lock());
  BMessage find(kSearch);
  browser->MessageReceived(&find);
  auto panel = dynamic_cast<PanelTools *>(browser->FindView("first panel tools"));
  assert(panel && panel->Current() == PanelPage::Search);
  auto search = panel->Page(PanelPage::Search);
  auto panelText = [&](const char *name) {
    return dynamic_cast<BTextControl *>(search->FindView(name));
  };
  panelText("search scope")->SetText(second.c_str());
  panelText("search expression")->SetText("beta");
  panelText("file extension")->SetText("pdf");
  auto panelStart = dynamic_cast<BButton *>(search->FindView("start search"));
  auto panelStatus = dynamic_cast<BStringView *>(search->FindView("search status"));
  assert(panelStart->Invoke() == B_OK);
  for (int i = 0; i < 500 && !strstr(panelStatus->Text(), "Complete snapshot"); ++i) {
    browser->Unlock();
    snooze(10000);
    assert(browser->Lock());
  }
  assert(strstr(panelStatus->Text(), "Complete snapshot: 1 result"));
  auto panelSections = dynamic_cast<BMenuField *>(search->FindView("search section"))->Menu();
  assert(static_cast<BInvoker *>(panelSections->ItemAt(2))->Invoke() == B_OK);
  auto panelMenu = dynamic_cast<BMenuField *>(search->FindView("recent searches"))->Menu();
  for (int i = 0; !panelMenu->CountItems() && i < 500; ++i) {
    browser->Unlock();
    snooze(10000);
    assert(browser->Lock());
  }
  assert(panelMenu->CountItems() == int(SearchHistory::Limit));
  BMessage stale(*panelMenu->ItemAt(0)->Message());
  browser->Unlock();
  assert(static_cast<BInvoker *>(menu("search section")->ItemAt(0))->Invoke() == B_OK);
  wait([&] { return remember->IsHidden(); });
  historySection();
  assert(recent->CountItems() == int(SearchHistory::Limit));
  assert(strstr(recent->ItemAt(recent->CountItems() - 1)->Label(), "filler4 "));
  toggle(false);
  run(second, "disabled", "");
  assert(strstr(recent->ItemAt(0)->Label(), "beta"));
  auto recall = [&](int index, const fs::path &path, const char *query, const char *ext) {
    assert(static_cast<BInvoker *>(recent->ItemAt(index))->Invoke() == B_OK);
    wait([&] { return remember->IsHidden(); });
    assert(field("search scope")->Text() == path.string());
    assert(!strcmp(field("search expression")->Text(), query));
    assert(!strcmp(field("file extension")->Text(), ext));
    assert(!*field("second search scope")->Text());
    assert(rows->CountRows() == 0 && start->IsEnabled());
  };
  for (int i : {0, 1}) {
    recall(i, i ? first : second, i ? "alpha" : "beta", i ? "txt" : "pdf");
    assert(start->Invoke() == B_OK);
    wait([&] { return rows->CountRows() == 1 && strstr(status->Text(), "Complete snapshot"); });
    historySection();
  }
  fs::rename(first, folder / "moved");
  recall(1, first, "alpha", "txt");
  assert(strstr(status->Text(), "unavailable"));
  assert(start->Invoke() == B_OK);
  wait([&] { return strstr(status->Text(), "Incomplete search") && start->IsEnabled(); });
  assert(!strstr(status->Text(), "Complete snapshot") && !rows->CountRows());
  historySection();
  const auto primary = folder / "moved", third = folder / "third";
  assert(fs::create_directory(third));
  assert(std::ofstream(second / "paired.txt") << "second");
  assert(std::ofstream(third / "paired.txt") << "third");
  toggle(true);
  run(primary, "", "txt", second);
  run(primary, "", "txt", third);
  assert(strstr(recent->ItemAt(0)->Label(), third.c_str()) &&
         strstr(recent->ItemAt(1)->Label(), second.c_str()));
  assert(static_cast<BInvoker *>(recent->ItemAt(1))->Invoke() == B_OK);
  wait([&] { return remember->IsHidden(); });
  assert(field("search scope")->Text() == primary.string() &&
         field("second search scope")->Text() == second.string() &&
         !*field("search expression")->Text() && !strcmp(field("file extension")->Text(), "txt") &&
         rows->CountRows() == 0);
  assert(start->Invoke() == B_OK);
  wait([&] { return rows->CountRows() == 2 && strstr(status->Text(), "Complete snapshot"); });
  historySection();
  toggle(false);
  assert(erase->Invoke() == B_OK);
  wait([&] { return !recent->CountItems(); });
  window->Quit();
  assert(browser->Lock());
  search->MessageReceived(&stale);
  assert(strstr(panelStatus->Text(), "no longer in history"));
  assert(SearchHistory::Read().entries.empty());
  browser->Quit();
  pid_t child = fork();
  assert(child >= 0);
  if (!child) {
    execl(argv[0], argv[0], folder.c_str(), nullptr);
    _exit(127);
  }
  int result;
  assert(waitpid(child, &result, 0) == child && WIFEXITED(result) && !WEXITSTATUS(result));
  fs::remove_all(folder);
  puts("PASS Smiðja Find files -> standalone recall; stale panel choice refused after clear; opt-in, bounded retention, two folder/filter replays, missing scope, opt-out and durable clear");
}
