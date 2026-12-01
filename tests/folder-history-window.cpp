// SPDX-License-Identifier: MIT
#include "FolderHistory.h"
#include "ApplicationServices.h"
#include "MainWindow.h"
#include "PanelTools.h"
#include "Pane.h"
#include "SavedPlaces.h"
#include "SavedSearches.h"
#include <MenuBar.h>
#include <MenuItem.h>
#include <TextView.h>
#include <map>
#include <Application.h>
#include <Button.h>
#include <Entry.h>
#include <ListView.h>
#include <Slider.h>
#include <StringView.h>
#include <TextControl.h>
#include <Window.h>
#include <cassert>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>

namespace fs = std::filesystem;

namespace {
template <typename Condition>
bool Wait(BWindow *window, Condition condition) {
  const auto until = system_time() + 10000000;
  while (system_time() < until) {
    if (!window->Lock())
      return false;
    const bool ready = condition();
    window->Unlock();
    if (ready)
      return true;
    snooze(20000);
  }
  return false;
}

BWindow *FindWindow(BApplication &app, const std::string &title) {
  for (int i = 0; i < app.CountWindows(); ++i) {
    auto *window = app.WindowAt(i);
    if (window && window->Title() == title) return window;
  }
  return nullptr;
}

std::map<fs::path, std::string> Contents(const fs::path &root) {
  std::map<fs::path, std::string> contents;
  for (const auto &entry : fs::recursive_directory_iterator(root)) {
    if (entry.is_directory()) contents[entry.path()] = "directory";
    else {
      std::ifstream input(entry.path(), std::ios::binary);
      assert(input);
      contents[entry.path()] = {std::istreambuf_iterator<char>(input), {}};
    }
  }
  return contents;
}

BMessage FolderReply(uint32 what, const fs::path &directory) {
  entry_ref ref;
  assert(get_ref_for_path(directory.c_str(), &ref) == B_OK);
  BMessage reply(what);
  assert(reply.AddRef("refs", &ref) == B_OK);
  return reply;
}
}

int main() {
  BApplication app("application/x-vnd.Listi-HistoryWindowTest");
  char temp[] = "/boot/home/listi-history-window-XXXXXX";
  assert(mkdtemp(temp));
  const fs::path root(temp), source = root/(std::string(245, 's') + "🍕s"), store = root/"store";
  const std::string longStem = "only-B" + std::string(240, 'x');
  const auto fileB = longStem + "🍕z.txt";
  fs::create_directory(source);
  fs::create_directory(store);
  const std::atomic_bool cancel(false);
  Listi::HistoryStore history(source, store);
  std::ofstream(source/fileB) << "B";
  history.Save(cancel);
  const std::string pointB = history.Points().GetString("point", "");
  fs::remove(source/fileB);
  const std::string oldText = "first line\nold line\n", newText = "first line\nnew line\n";
  std::ofstream(source/"only-A") << oldText;
  history.Save(cancel);

  BrowserRequest request;
  request.path = source;
  request.localLayout = true;
  auto browser = CreateMainWindow(Preferences{}, {}, {}, false, {}, false, request);
  browser->Show();
  assert(Wait(browser, [&] {
    for (const char *name : {"first panel tools", "second panel tools"}) {
      auto &pane = static_cast<Listi::PanelTools *>(browser->FindView(name))->Files();
      if (pane.Path() == source.string() && pane.LocationValid() && !pane.IsScanning()) return true;
    }
    return false;
  }));
  assert(browser->Lock());
  auto menu = static_cast<BMenuBar *>(browser->FindView("menu"));
  auto item = menu->FindItem(Listi::kFolderHistory);
  assert(item && std::string(item->Menu()->Name()) == "Files");
  assert(static_cast<BInvoker *>(item)->Invoke() == B_OK);
  browser->Unlock();
  BWindow *window = nullptr;
  assert(Wait(browser, [&] { return (window = FindWindow(app, "Folder history")) != nullptr; }));
  assert(window && window->Lock());
  auto view = window->FindView("folder history browser");
  auto timeline = dynamic_cast<BSlider *>(window->FindView("version timeline"));
  auto list = dynamic_cast<BListView *>(window->FindView("saved files"));
  auto status = dynamic_cast<BStringView *>(window->FindView("history status"));
  auto restore = dynamic_cast<BButton *>(window->FindView("Restore folder…"));
  auto refresh = dynamic_cast<BButton *>(window->FindView("Refresh"));
  auto confirm = dynamic_cast<BButton *>(window->FindView("Restore copy"));
  auto destination = dynamic_cast<BTextControl *>(window->FindView("restore path"));
  window->Unlock();
  assert(view && timeline && list && status && restore && refresh && confirm && destination);
  assert(Wait(window, [&] { return refresh->IsEnabled(); }));
  BMessenger target(view);
  auto chosen = FolderReply('fbcn', store);
  assert(target.SendMessage(&chosen) == B_OK);
  auto hasRow = [&](const std::string &prefix) {
    for (int32 i = 0; i < list->CountItems(); ++i) {
      auto *item = dynamic_cast<BStringItem *>(list->ItemAt(i));
      if (item && std::string(item->Text()).find(prefix) == 0)
        return true;
    }
    return false;
  };
  assert(Wait(window, [&] {
    return timeline->Value() == 1 && restore->IsEnabled() && hasRow("only-A");
  }));

  assert(window->Lock());
  auto compare = dynamic_cast<BButton *>(window->FindView("Compare with current"));
  for (int32 i = 0; i < list->CountItems(); ++i) {
    auto *item = dynamic_cast<BStringItem *>(list->ItemAt(i));
    if (item && std::string(item->Text()).find("only-A") == 0) list->Select(i);
  }
  window->Unlock();
  assert(compare && Wait(window, [&] { return compare->IsEnabled(); }));
  auto compareText = [&](const std::string &saved, const std::string &current, bool error) {
    const auto before = Contents(root);
    assert(window->Lock());
    assert(compare->Invoke() == B_OK);
    window->Unlock();
    BWindow *result = nullptr;
    assert(Wait(window, [&] { return (result = FindWindow(app, "Compare with current")) != nullptr; }));
    assert(result->Lock());
    auto *left = dynamic_cast<BTextView *>(result->FindView("saved text"));
    auto *right = dynamic_cast<BTextView *>(result->FindView("current text"));
    assert(left && right && !left->IsEditable() && !right->IsEditable());
    assert(left->Text() == saved);
    if (error) assert(std::string(right->Text()).find(current) != std::string::npos);
    else assert(right->Text() == current);
    assert(left->ConvertToScreen(BPoint(0,0)).x < right->ConvertToScreen(BPoint(0,0)).x);
    result->Quit();
    assert(Contents(root) == before);
  };
  std::ofstream(source/"only-A") << newText;
  compareText(oldText, newText, false);
  fs::remove(source/"only-A");
  compareText(oldText, "Open current file", true);
  std::ofstream(source/"only-A").put(0);
  compareText(oldText, "binary content", true);
  std::ofstream(source/"only-A") << std::string(256 * 1024 + 1, 'x');
  compareText(oldText, "exceeds the comparison limit", true);
  std::ofstream(source/"only-A") << newText;
  fs::path object;
  for (const auto &[path, bytes] : Contents(store))
    if (bytes == oldText) object = path;
  assert(!object.empty());
  std::ofstream(object) << "damaged";
  compareText("Saved file content is damaged.", newText, false);
  std::ofstream(object) << oldText;
  std::cout << "PASS Files > Folder history > Compare with current: changed line, missing, binary, oversized and damaged saved content. Both read-only columns and unchanged fixture tree verified.\n";

  // The slider can move before its queued load message is handled. Process
  // another control's update first while the looper cannot dispatch that load.
  fs::rename(store/pointB, root/"held-manifest");
  assert(window->Lock());
  timeline->SetValue(0);
  view->MessageReceived(list->SelectionMessage());
  assert(std::string(timeline->Label()).find("(1/2)") != std::string::npos &&
         list->CountItems() == 0 && !restore->IsEnabled());
  view->MessageReceived(timeline->Message());
  assert(list->CountItems() == 0 && !restore->IsEnabled());
  window->Unlock();
  assert(Wait(window, [&] {
    return std::string(status->Text()).find("Could not load the selected version") == 0 &&
           list->CountItems() == 0 && !restore->IsEnabled();
  }));
  fs::rename(root/"held-manifest", store/pointB);
  assert(window->Lock());
  assert(refresh->Invoke() == B_OK);
  window->Unlock();
  assert(Wait(window, [&] {
    return timeline->Value() == 0 && restore->IsEnabled() && list->CountItems() == 1 &&
           hasRow("only-B");
  }));

  // Deliver the destination picker's normal reply; use the actual confirmation
  // button and verify which version was restored, not just its completion status.
  auto suggestion = FolderReply('fbsu', root);
  assert(suggestion.AddString("point", pointB.c_str()) == B_OK);
  assert(target.SendMessage(&suggestion) == B_OK);
  const auto copy = root/(std::string(245, 's') + " restored");
  assert(Wait(window, [&] {
    return !confirm->IsHidden() && destination->Text() == copy.string();
  }));
  assert(window->Lock());
  assert(confirm->Invoke() == B_OK);
  window->Unlock();
  assert(Wait(window, [&] {
    return std::string(status->Text()) == "Restored copy: " + copy.string();
  }));
  std::string data;
  std::ifstream(copy/fileB) >> data;
  assert(data == "B" && !fs::exists(copy/"only-A"));
  std::ofstream(root/fileB) << "keep";
  assert(suggestion.AddString("file", fileB.c_str()) == B_OK);
  assert(target.SendMessage(&suggestion) == B_OK);
  const auto fileCopy = root/(longStem + " (2).txt");
  assert(Wait(window, [&] {
    return !confirm->IsHidden() && destination->Text() == fileCopy.string();
  }));
  assert(window->Lock());
  assert(confirm->Invoke() == B_OK);
  window->Unlock();
  assert(Wait(window, [&] {
    return std::string(status->Text()) == "Restored copy: " + fileCopy.string();
  }));
  std::ifstream(fileCopy) >> data;
  assert(data == "B");
  std::ifstream(root/fileB) >> data;
  assert(data == "keep");
  assert(window->Lock());
  window->Quit();
  assert(browser->Lock());
  browser->Quit();
  fs::remove_all(root);
  std::cout << "PASS selected history point stays unambiguous through failure, retry and restore\n";
}
