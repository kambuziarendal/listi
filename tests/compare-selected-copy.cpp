// SPDX-License-Identifier: MIT
#include "Common.h"
#include "FolderCompare.h"
#include "MainWindow.h"
#include "PanelTools.h"
#include "Pane.h"
#include "SavedPlaces.h"
#include "SavedSearches.h"
#include <Application.h>
#include <Button.h>
#include <ColumnListView.h>
#include <ColumnTypes.h>
#include <MenuBar.h>
#include <MenuItem.h>
#include <TextView.h>
#include <Window.h>
#include <cassert>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <map>

namespace fs = std::filesystem;
using Inventory = std::map<std::string, std::string>;
static Inventory Read(const fs::path &folder) {
  Inventory result;
  for (const auto &entry : fs::directory_iterator(folder)) {
    std::ifstream file(entry.path(), std::ios::binary);
    result[entry.path().filename().string()] = std::string(std::istreambuf_iterator<char>(file), {});
  }
  return result;
}
template<class F> static void Wait(BWindow *window, const char *action, F ready) {
  for (int i = 0; i < 500; ++i) {
    assert(window->Lock());
    const bool done = ready();
    window->Unlock();
    if (done) return;
    snooze(20000);
  }
  fprintf(stderr, "Timed out: %s\n", action);
  abort();
}
int main() {
  setvbuf(stdout, nullptr, _IOLBF, 0);
  BApplication app("application/x-vnd.Listi-compare-selection-test");
  char scratch[] = "/tmp/listi-compare-selected-XXXXXX";
  assert(mkdtemp(scratch));
  const auto root = fs::canonical(scratch);
  const auto left = root / "left", right = root / "right";
  fs::create_directory(left);
  fs::create_directory(right);
  std::ofstream(left / "a", std::ios::binary).write("a\0b\377", 4);
  std::ofstream(left / "b") << "second";
  std::ofstream(left / "c") << "unselected";
  std::ofstream(right / "keep") << "destination only";
  const auto original = Read(left);
  auto expected = Read(right);
  auto window = CreateMainWindow(Preferences{}, BMessenger{}, {}, false, {}, false);
  BMessage layout(kWorkspace);
  layout.AddInt32("workspace", int32(Workspace::tviskipt));
  window->MessageReceived(&layout);
  auto pane = [&](const char *n) -> Pane & {
    return static_cast<Listi::PanelTools *>(window->FindView(n))->Files();
  };
  auto &source = pane("first panel tools"), &destination = pane("second panel tools");
  source.Navigate(left.c_str());
  destination.Navigate(right.c_str());
  window->Show();
  Wait(window, "invoke View menu", [&] {
    if (source.IsScanning() || destination.IsScanning() ||
        left != source.Path() || right != destination.Path()) return false;
    auto menu = static_cast<BMenuBar *>(window->FindView("menu"));
    BMenuItem *action = nullptr;
    for (int32 i = 0; i < menu->CountItems(); ++i) {
      auto *item = menu->ItemAt(i);
      if (std::string(item->Label()) == "View" && item->Submenu())
        action = item->Submenu()->FindItem(kCompareFolders);
    }
    assert(action && action->IsEnabled());
    return static_cast<BInvoker *>(action)->Invoke() == B_OK;
  });
  BWindow *dialog = nullptr;
  Wait(window, "comparison window", [&] {
    for (int i = 0; i < app.CountWindows(); ++i) {
      auto w = app.WindowAt(i);
      if (w && std::string(w->Title()) == "Listi: Compare folders") dialog = w;
    }
    return dialog != nullptr;
  });
  auto button = [&](const char *name) { return static_cast<BButton *>(dialog->FindView(name)); };
  auto table = [&] { return static_cast<BColumnListView *>(dialog->FindView("folder comparison results")); };
  for (bool stale : {false, true}) {
    Wait(dialog, "compare", [&] { auto *quick = button("compare by size");
      assert(quick);
      return quick->Invoke() == B_OK; });
    Wait(dialog, "select candidates", [&] {
      if (FolderCompareBusy() || table()->CountRows() != (stale ? 3 : 4)) return false;
      assert(!button("copy selected candidates")->IsEnabled());
      for (int i = 0; i < table()->CountRows(); ++i) {
        auto row = table()->RowAt(i);
        std::string name = static_cast<BStringField *>(row->GetField(0))->String();
        if (stale ? name == "c" : name == "a" || name == "b") table()->AddToSelection(row);
      }
      table()->SelectionChanged();
      return true;
    });
    Wait(dialog, "apply selected", [&] {
      auto apply = button("copy selected candidates");
      if (!apply->IsEnabled()) return false;
      assert(Read(left) == original && Read(right) == expected);
      if (stale) std::ofstream(left / "c") << "changed after comparison";
      else {
        expected["b"] = "appeared after selection";
        std::ofstream(right / "b") << expected["b"];
      }
      return apply->Invoke() == B_OK;
    });
    Wait(dialog, "per-row receipts", [&] {
      auto summary = static_cast<BTextView *>(dialog->FindView("compare summary"));
      std::string text = summary->Text();
      if (FolderCompareBusy() || text.find("not confirmed copied") == std::string::npos) return false;
      for (int i = 0; i < table()->CountRows(); ++i) {
        auto row = table()->RowAt(i);
        std::string name = static_cast<BStringField *>(row->GetField(0))->String();
        std::string result = static_cast<BStringField *>(row->GetField(4))->String();
        if (!stale && name == "a") assert(result.find("Copied:") == 0);
        if (!stale && name == "b") assert(result.find("exists") != std::string::npos);
        if (stale && name == "c") assert(result.find("changed") != std::string::npos);
        printf("%s: %s\n", name.c_str(), result.c_str());
      }
      return true;
    });
    expected["a"] = original.at("a");
    assert(Read(right) == expected);
    if (!stale) assert(Read(left) == original);
  }
  assert(dialog->Lock());
  dialog->Quit();
  // An incomplete plan and a replaced parent are never write authority.
  fs::create_directory(left / "nested");
  fs::create_directory(right / "nested");
  std::ofstream(left / "nested" / "file") << "nested";
  std::ofstream(left / "nested" / "replaced") << "same bytes";
  std::ofstream(left / "nested" / "good") << "nested original";
  const auto plan = Listi::CompareFolders({left.string(), right.string(), false});
  assert(plan.complete);
  auto apply = [&](const char *relative) {
    auto item = std::find_if(plan.entries.begin(), plan.entries.end(),
        [&](const auto &row) { return row.relative == relative; });
    assert(item != plan.entries.end());
    return Listi::CopyComparedFile(plan, size_t(item - plan.entries.begin()), {});
  };
  assert(apply("nested/good").find("Copied:") == 0);
  fs::remove(left / "nested" / "replaced");
  std::ofstream(left / "nested" / "replaced") << "same bytes";
  assert(apply("nested/replaced").find("Skipped:") == 0);
  fs::rename(right / "nested", root / "outside");
  fs::create_directory_symlink(root / "outside", right / "nested");
  assert(apply("nested/file").find("Skipped:") == 0);
  const Inventory nestedExpected{{"good", "nested original"}};
  assert(Read(root / "outside") == nestedExpected);
  const auto incomplete = Listi::CompareFolders({left.string(), right.string(), false, 1});
  assert(!incomplete.complete && Listi::CopyComparedFile(incomplete, 0, {}).find("Skipped:") == 0);
  puts("View menu and selected copy: bytes, inventory, changed source, linked destination parent and incomplete plan verified.");
  assert(window->Lock());
  window->Quit();
  fs::remove_all(root);
}
