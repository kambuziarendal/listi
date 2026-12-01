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
#include <CheckBox.h>
#include <TextControl.h>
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
static std::string ReadFile(const fs::path &path) {
  std::ifstream file(path, std::ios::binary);
  assert(file);
  return std::string(std::istreambuf_iterator<char>(file), {});
}
static Inventory Read(const fs::path &folder) {
  Inventory result;
  for (const auto &entry : fs::directory_iterator(folder))
    result[entry.path().filename().string()] = ReadFile(entry.path());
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
  // Reopen the result through the original comparison controls, then apply
  // only one of two eligible files that live below different missing folders.
  fs::create_directories(left / "common" / "fresh" / "selected");
  fs::create_directories(left / "common" / "fresh" / "unselected");
  fs::create_directory(right / "common");
  std::ofstream(left / "common" / "fresh" / "selected" / "one", std::ios::binary).write("x\0y", 3);
  std::ofstream(left / "common" / "fresh" / "selected" / "two") << "second sibling";
  std::ofstream(left / "common" / "fresh" / "unselected" / "other") << "untouched";
  std::ofstream(right / "common" / "keep") << "right-only";
  const auto fresh = right / "common" / "fresh";
  const auto detail = [&] {
    return std::string(static_cast<BTextView *>(dialog->FindView("compare detail"))->Text());
  };
  const auto rowResult = [&](const std::string &relative) {
    for (int i = 0; i < table()->CountRows(); ++i) {
      const auto row = table()->RowAt(i);
      if (relative == static_cast<BStringField *>(row->GetField(0))->String())
        return std::string(static_cast<BStringField *>(row->GetField(4))->String());
    }
    return std::string();
  };
  const auto select = [&](const std::string &relative) {
    for (int i = 0; i < table()->CountRows(); ++i) {
      const auto row = table()->RowAt(i);
      if (relative == static_cast<BStringField *>(row->GetField(0))->String()) {
        table()->AddToSelection(row);
        table()->SelectionChanged();
        return;
      }
    }
    assert(false);
  };
  const char *one = "common/fresh/selected/one";
  const char *two = "common/fresh/selected/two";
  const char *other = "common/fresh/unselected/other";
  Wait(dialog, "compare nested paths", [&] { return button("compare by size")->Invoke() == B_OK; });
  Wait(dialog, "both missing-folder files are available", [&] {
    if (FolderCompareBusy() || rowResult(other).empty()) return false;
    assert(rowResult(one) == Listi::ComparePlanLabel(Listi::ComparePlan::CopyFile));
    assert(rowResult(other) == Listi::ComparePlanLabel(Listi::ComparePlan::CopyFile));
    select(one);
    return true;
  });
  const auto copyButton = [&] { return button("copy selected candidates"); };
  const auto confirm = [&] { return button("confirm compared copy"); };
  const auto preview = [&] {
    Wait(dialog, "display copy confirmation", [&] {
      return copyButton()->IsEnabled() && copyButton()->Invoke() == B_OK;
    });
    Wait(dialog, "preview only the selected file and needed folders", [&] {
      if (!confirm()->IsEnabled()) return false;
      assert(detail() == "Source: " + left.string() + "\nDestination: " + right.string() +
          "\nNew folders on the right:\n" + fresh.string() + "\n" +
          (fresh / "selected").string() + "\n\nSelected files to copy:\n" + one);
      assert(!fs::exists(fresh));
      return true;
    });
  };
  preview();
  Wait(dialog, "cancel confirmation", [&] { return button("compare cancel")->Invoke() == B_OK; });
  Wait(dialog, "cancelled confirmation produced no writes", [&] {
    if (confirm()->IsEnabled()) return false;
    assert(!FolderCompareBusy() && !fs::exists(fresh));
    return true;
  });
  preview();
  Wait(dialog, "confirm nested copy", [&] { return confirm()->Invoke() == B_OK; });
  Wait(dialog, "nested copy receipt", [&] {
    return !FolderCompareBusy() && rowResult(one).find("Copied:") == 0;
  });
  const Inventory oneExpected{{"one", std::string("x\0y", 3)}};
  assert(Read(fresh / "selected") == oneExpected);
  assert(!fs::exists(fresh / "unselected"));
  assert(Read(left / "common" / "fresh" / "selected").at("two") == "second sibling");
  assert(Read(left / "common" / "fresh" / "selected").at("one") == oneExpected.at("one"));
  assert(Read(left / "common" / "fresh" / "unselected").at("other") == "untouched");

  // The previously created parent is pinned and no longer needs confirmation.
  Wait(dialog, "select next sibling", [&] { select(two); return true; });
  Wait(dialog, "copy using the already-created folder", [&] {
    return copyButton()->IsEnabled() && copyButton()->Invoke() == B_OK;
  });
  Wait(dialog, "second copy receipt", [&] {
    return !FolderCompareBusy() && rowResult(two).find("Copied:") == 0;
  });
  assert(Read(fresh / "selected").at("two") == "second sibling");
  assert(!fs::exists(fresh / "unselected"));
  assert(ReadFile(right / "common" / "keep") == "right-only");

  // A right-side symlink substituted after preview is never traversed.
  Wait(dialog, "select the other subtree", [&] { select(other); return true; });
  Wait(dialog, "preview the other subtree", [&] {
    return copyButton()->IsEnabled() && copyButton()->Invoke() == B_OK;
  });
  fs::create_directory(root / "untouched");
  Wait(dialog, "substitute a link after preview", [&] {
    if (!confirm()->IsEnabled()) return false;
    fs::create_directory_symlink(root / "untouched", fresh / "unselected");
    return confirm()->Invoke() == B_OK;
  });
  Wait(dialog, "show refused link substitution", [&] {
    return !FolderCompareBusy() && rowResult(other).find("Skipped:") == 0;
  });
  assert(fs::is_empty(root / "untouched"));
  // Reverse the plan without changing either path or navigating a panel.
  const auto rightTree = right / "reverse";
  const auto leftTree = left / "reverse";
  fs::create_directories(rightTree / "selected");
  fs::create_directories(rightTree / "other");
  std::ofstream(rightTree / "selected" / "binary", std::ios::binary).write("r\0l\377", 4);
  std::ofstream(rightTree / "other" / "skip") << "leave on right";
  std::ofstream(right / "contested") << "right source";
  std::ofstream(right / "changed") << "original revision";
  auto direction = static_cast<BCheckBox *>(dialog->FindView("compare direction"));
  Wait(dialog, "choose right as source", [&] {
    assert(direction && direction->IsEnabled());
    direction->SetValue(B_CONTROL_ON);
    return direction->Invoke() == B_OK;
  });
  Wait(dialog, "old plan discarded", [&] {
    return !table()->CountRows() && !copyButton()->IsEnabled() &&
           !strcmp(copyButton()->Label(), "Copy selected right to left") &&
           button("compare by size")->Invoke() == B_OK;
  });
  const std::string chosen = "reverse/selected/binary";
  auto selectReverse = [&](const std::string &name) {
    Wait(dialog, "select one right-only file", [&] {
      if (FolderCompareBusy() || rowResult(name).empty()) return false;
      assert(rowResult(name) == "Copy candidate");
      table()->DeselectAll();
      select(name);
      return true;
    });
    Wait(dialog, "open reverse preview", [&] {
      return copyButton()->IsEnabled() && copyButton()->Invoke() == B_OK;
    });
    Wait(dialog, "inspect reverse preview", [&] {
      if (!confirm()->IsEnabled()) return false;
      std::string preview = "Source: " + right.string() + "\nDestination: " + left.string();
      if (name == chosen)
        preview += "\nNew folders on the left:\n" + leftTree.string() + "\n" +
                   (leftTree / "selected").string();
      assert(detail() == preview + "\n\nSelected files to copy:\n" + name);
      assert(!direction->IsEnabled());
      return true;
    });
  };
  selectReverse(chosen);
  assert(!fs::exists(leftTree));
  Wait(dialog, "cancel reverse plan", [&] { return button("compare cancel")->Invoke() == B_OK; });
  Wait(dialog, "cancel leaves destination untouched", [&] { return !confirm()->IsEnabled() && !fs::exists(leftTree); });
  selectReverse(chosen);
  Wait(dialog, "confirm right to left", [&] { return confirm()->Invoke() == B_OK; });
  Wait(dialog, "reverse receipt", [&] { return !FolderCompareBusy() && rowResult(chosen).find("Copied:") == 0; });
  assert(ReadFile(left / chosen) == std::string("r\0l\377", 4) && ReadFile(left / chosen) == ReadFile(right / chosen));
  assert(!fs::exists(leftTree / "other") && ReadFile(rightTree / "other" / "skip") == "leave on right");
  for (const std::string name : {"contested", "changed"}) {
    selectReverse(name);
    if (name == "contested") std::ofstream(left / name) << "late occupant";
    else std::ofstream(right / name) << "modified since comparison";
    Wait(dialog, "confirm obsolete plan", [&] { return confirm()->Invoke() == B_OK; });
    Wait(dialog, "stale row reports refusal", [&] {
      return !FolderCompareBusy() && rowResult(name).find(name == "contested" ? "exists" : "changed") != std::string::npos;
    });
  }
  assert(ReadFile(left / "contested") == "late occupant" && ReadFile(right / "contested") == "right source");
  assert(!fs::exists(left / "changed") && ReadFile(right / "changed") == "modified since comparison");
  assert(!fs::exists(leftTree / "other"));
  assert(window->Lock());
  assert(left == source.Path() && right == destination.Path());
  window->Unlock();
  puts("PASS View > Compare folders: reverse selected-only copy, explicit roots and subfolders, cancel, occupied target and stale source; panels unchanged.");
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
  fs::create_directories(left / "partial" / "new" / "sub");
  fs::create_directory(right / "partial");
  std::ofstream(left / "partial" / "new" / "sub" / "file") << "partial original";
  const auto partial = Listi::CompareFolders({left.string(), right.string(), false});
  const auto item = std::find_if(partial.entries.begin(), partial.entries.end(),
      [](const auto &row) { return row.relative == "partial/new/sub/file"; });
  assert(partial.complete && item != partial.entries.end() && item->copyFile);
  Listi::TransferControl stop;
  stop.proceed = [&] { return !fs::exists(right / "partial" / "new"); };
  const auto receipt = Listi::CopyComparedFile(partial, size_t(item - partial.entries.begin()), stop);
  assert(receipt.find("Skipped: cancelled.") == 0);
  assert(receipt.find((right / "partial" / "new").string()) != std::string::npos);
  assert(fs::is_empty(right / "partial" / "new"));
  assert(Read(left / "partial" / "new" / "sub").at("file") == "partial original");

  puts("View menu and selected copy: bytes, inventory, nested confirmation and cancellation, partial creation receipts, and stale plans verified.");
  assert(window->Lock());
  window->Quit();
  fs::remove_all(root);
}
