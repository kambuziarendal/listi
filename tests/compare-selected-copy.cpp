// SPDX-License-Identifier: MIT
#include "Common.h"
#include "ArchiveJobs.h"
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
#include <ListView.h>
#include <MenuBar.h>
#include <MenuItem.h>
#include <StringItem.h>
#include <TextView.h>
#include <Window.h>
#include <algorithm>
#include <cassert>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <tuple>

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
  auto openComparison = [&](const std::string &leftPath, const std::string &rightPath) {
    Wait(window, "invoke View menu", [&] {
      if (source.IsScanning() || destination.IsScanning() ||
          leftPath != source.Path() || rightPath != destination.Path()) return false;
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
    BWindow *opened = nullptr;
    Wait(window, "comparison window", [&] {
      for (int i = 0; i < app.CountWindows(); ++i) {
        auto w = app.WindowAt(i);
        if (w && std::string(w->Title()) == "Listi: Compare folders") opened = w;
      }
      return opened != nullptr;
    });
    return opened;
  };
  BWindow *dialog = openComparison(left.string(), right.string());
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
  const auto inputs = root / "zip-inputs", target = root / "zip-target";
  fs::create_directories(inputs / "sub");
  fs::create_directory(target);
  std::ofstream(inputs / "sub" / "binary", std::ios::binary).write("z\0p", 3);
  std::vector<std::string> members{(inputs / "sub").string()};
  for (const char *name : {"same", "different", "occupied", "stale", "unused"}) {
    std::ofstream(inputs / name) << "zip";
    members.push_back((inputs / name).string());
  }
  auto zip = Listi::PrepareArchiveJob(false, members);
  Listi::SetArchiveDestination(zip, root.string(), "source.zip");
  assert(Listi::Run(zip, {}).completed == 1);
  const auto originalZip = ReadFile(zip.destination);
  const auto url = Listi::OpenArchive(zip.destination);
  assert(!url.empty());
  std::ofstream(target / "same") << "zip";
  std::ofstream(target / "different") << "ZIP";
  std::ofstream(target / "keep") << "local";
  assert(window->Lock());
  source.Navigate(url.c_str());
  destination.Navigate(target.c_str());
  window->Unlock();
  dialog = openComparison(url, target.string());
  Wait(dialog, "hash ZIP and destination", [&] { auto hash = button("compare by hash"); assert(hash); return hash->Invoke() == B_OK; });
  Wait(dialog, "ZIP plan", [&] {
    if (FolderCompareBusy() || rowResult("unused").empty()) return false;
    assert(rowResult("unused") == "Copy candidate" && rowResult("different") == "Conflict: review");
    assert(rowResult("keep") == "Keep on right");
    const auto summary = static_cast<BTextView *>(dialog->FindView("compare summary"));
    assert(std::string(summary->Text()).find("1 SHA-256 matches") != std::string::npos);
    return true;
  });
  auto reviewZip = [&](bool stale) {
    Wait(dialog, "select ZIP members", [&] {
      table()->DeselectAll();
      if (stale) select("stale");
      else { select("sub/binary"); select("occupied"); }
      return true;
    });
    Wait(dialog, "review ZIP selection", [&] {
      return copyButton()->IsEnabled() && copyButton()->Invoke() == B_OK;
    });
    Wait(dialog, "ZIP confirmation", [&] {
      return confirm()->IsEnabled() && detail().find(stale ? "stale" : "sub/binary") != std::string::npos;
    });
  };
  reviewZip(false);
  Wait(dialog, "cancel ZIP selection", [&] { return button("compare cancel")->Invoke() == B_OK; });
  Wait(dialog, "ZIP cancellation", [&] { return !confirm()->IsEnabled(); });
  assert(!fs::exists(target / "sub") && !fs::exists(target / "occupied"));
  reviewZip(false);
  std::ofstream(target / "occupied") << "late arrival";
  Wait(dialog, "confirm selected ZIP members", [&] { return confirm()->Invoke() == B_OK; });
  Wait(dialog, "partial ZIP outcome", [&] {
    return !FolderCompareBusy() && rowResult("sub/binary").find("Copied:") == 0 &&
           rowResult("occupied").find("exists") != std::string::npos;
  });
  assert(ReadFile(target / "sub" / "binary") == std::string("z\0p", 3));
  assert(ReadFile(target / "same") == "zip" && ReadFile(target / "different") == "ZIP");
  assert(ReadFile(target / "keep") == "local" && ReadFile(target / "occupied") == "late arrival");
  assert(!fs::exists(target / "unused") && ReadFile(zip.destination) == originalZip);
  reviewZip(true);
  fs::rename(zip.destination, root / "held.zip");
  fs::copy_file(root / "held.zip", zip.destination);
  Wait(dialog, "confirm after ZIP replacement", [&] { return confirm()->Invoke() == B_OK; });
  Wait(dialog, "stale ZIP receipt", [&] {
    return !FolderCompareBusy() && rowResult("stale").find("changed") != std::string::npos;
  });
  assert(!fs::exists(target / "stale") && ReadFile(zip.destination) == originalZip);
  assert(ReadFile(root / "held.zip") == originalZip);
  assert(dialog->Lock());
  dialog->Quit();
  puts("PASS open ZIP > View > Compare folders: hash classification, cancel, partial selected copy, archive replacement and byte readback.");

  const auto tarInputs = root / "tar-inputs";
  fs::create_directory(tarInputs);
  std::vector<std::string> tarMembers;
  for (const char *name : {"appears", "existing", "stale"}) {
    std::ofstream(tarInputs / name) << "TAR source";
    tarMembers.push_back((tarInputs / name).string());
  }
  auto tar = Listi::PrepareArchiveJob(false, tarMembers);
  tar.archiveFormat = "tar";
  Listi::SetArchiveDestination(tar, root.string(), "source.tar");
  const auto createdTar = Listi::Run(tar, {});
  assert(createdTar.completed == 1 && createdTar.errors.empty());
  const auto tarBytes = ReadFile(tar.destination);
  const auto missing = [](Pane &pane) {
    auto *rows = dynamic_cast<BListView *>(pane.FindView("comparison missing rows"));
    assert(rows);
    return rows;
  };
  const auto label = [](BListView &rows, int32 index) {
    auto *item = dynamic_cast<BStringItem *>(rows.ItemAt(index));
    assert(item && !item->IsEnabled());
    return std::string(item->Text());
  };

  // View > Compare folders feeds only the real local destination panel,
  // regardless of which physical side supplies the plain TAR.
  for (bool fromRight : {false, true}) {
    const auto local = root / (fromRight ? "tar-target-left" : "tar-target-right");
    fs::create_directory(local);
    std::ofstream(local / "existing") << "destination's own bytes";
    const auto tarUrl = Listi::OpenArchive(tar.destination);
    assert(!tarUrl.empty());
    const auto leftPath = fromRight ? local.string() : tarUrl;
    const auto rightPath = fromRight ? tarUrl : local.string();
    auto &localPane = fromRight ? source : destination;
    auto &archivePane = fromRight ? destination : source;
    assert(window->Lock());
    source.Navigate(leftPath.c_str());
    destination.Navigate(rightPath.c_str());
    window->Unlock();
    dialog = openComparison(leftPath, rightPath);
    if (fromRight) {
      Wait(dialog, "choose TAR on the right as comparison source", [&] {
        auto *reverse = static_cast<BCheckBox *>(dialog->FindView("compare direction"));
        assert(reverse && reverse->IsEnabled());
        reverse->SetValue(B_CONTROL_ON);
        return reverse->Invoke() == B_OK;
      });
    }
    Wait(dialog, "start read-only TAR comparison", [&] {
      return button(fromRight ? "compare by hash" : "compare by size")->Invoke() == B_OK;
    });
    // DisplayedRows also includes the navigation row. Compare the entire
    // inventory, including duplicates, independently of the current sort.
    auto hasLocalRows = [&](bool arrived) {
      using Row = std::tuple<std::string, std::string, bool>;
      std::multiset<Row> expectedRows{{"..", local.parent_path().string(), true},
                                     {"existing", (local / "existing").string(), false}};
      if (arrived)
        expectedRows.emplace("appears", (local / "appears").string(), false);
      std::multiset<Row> actual;
      for (const auto *row : localPane.DisplayedRows())
        actual.emplace(row->name, row->path, row->parent);
      if (actual != expectedRows) return false;
      for (const auto &[name, path, parent] : actual)
        printf("TAR target %s, %s arrival: name=%s path=%s parent=%d\n",
               fromRight ? "left" : "right", arrived ? "after" : "before",
               name.c_str(), path.c_str(), int(parent));
      return true;
    };
    Wait(window, "plain TAR labels appear only on the local panel", [&] {
      auto *rows = missing(localPane);
      if (rows->CountItems() != 2 || rows->IsHidden()) return false;
      assert(label(*rows, 0) == "Missing here: appears");
      assert(label(*rows, 1) == "Missing here: stale");
      assert(missing(archivePane)->CountItems() == 0);
      const auto selection = localPane.Selected();
      rows->MouseDown(rows->ItemFrame(0).LeftTop());
      rows->KeyDown(" ", 1);
      assert(rows->CurrentSelection() == -1 && rows->Invoke() == B_NOT_ALLOWED);
      assert(localPane.Selected() == selection);
      return hasLocalRows(false);
    });
    Wait(dialog, "TAR comparison cannot copy a selected missing member", [&] {
      if (FolderCompareBusy() || !table()->CountRows()) return false;
      select("stale");
      return true;
    });
    Wait(dialog, "TAR selection remains read-only", [&] {
      assert(!copyButton()->IsEnabled() && !confirm()->IsEnabled());
      return true;
    });
    assert(!fs::exists(local / "appears") && !fs::exists(local / "stale"));

    std::ofstream(local / "appears") << "late local file";
    Wait(window, "local arrival replaces only its corresponding TAR label", [&] {
      auto *rows = missing(localPane);
      if (rows->CountItems() != 1 || label(*rows, 0) != "Missing here: stale") return false;
      return hasLocalRows(true);
    });
    const auto held = root / (fromRight ? "held-right.tar" : "held-left.tar");
    fs::rename(tar.destination, held);
    fs::copy_file(held, tar.destination);
    Wait(window, "byte-identical TAR replacement withdraws labels without comparing again", [&] {
      const auto *rows = missing(localPane);
      return !rows->CountItems() && rows->IsHidden();
    });
    assert(ReadFile(held) == tarBytes && ReadFile(tar.destination) == tarBytes);
    const Inventory expectedTarTarget{{"appears", "late local file"},
                                      {"existing", "destination's own bytes"}};
    assert(Read(local) == expectedTarTarget);
    assert(window->Lock());
    assert(leftPath == source.Path() && rightPath == destination.Path());
    window->Unlock();
    assert(dialog->Lock());
    dialog->Quit();
  }
  puts("PASS plain TAR > View > Compare folders: read-only labels on either local panel, target arrival and stale archive withdrawal.");

  if (const char *server = getenv("LISTI_TEST_FTP_COMPARE")) {
    const std::string ftp = std::string(server) + "/source";
    Listi::Connection guest;
    guest.username = "anonymous";
    guest.password = "fixture-only";
    Listi::SetConnection(ftp, guest);
    const auto local = root / "ftp-target";
    fs::create_directory(local);
    std::ofstream(local / "same") << "ftp";
    std::ofstream(local / "different") << "FTP";
    std::ofstream(local / "keep") << "local only";
    std::ofstream(local / "unlisted") << "not compared";
    const auto before = Read(local);
    assert(window->Lock());
    source.Navigate(ftp.c_str());
    destination.Navigate(local.c_str());
    window->Unlock();
    dialog = openComparison(ftp, local.string());
    auto summary = [&] { return std::string(static_cast<BTextView *>(dialog->FindView("compare summary"))->Text()); };
    for (bool checksum : {false, true}) {
      Wait(dialog, "start FTP comparison", [&] {
        auto *show = static_cast<BCheckBox *>(dialog->FindView("compare show matches"));
        show->SetValue(B_CONTROL_ON);
        return button(checksum ? "compare by hash" : "compare by size")->Invoke() == B_OK;
      });
      Wait(dialog, "FTP one-way plan", [&] {
        if (FolderCompareBusy() || summary().find(checksum ? "Select verified" : "prepare downloads") == std::string::npos ||
            summary().find(checksum ? "SHA-256 comparison." : "Quick size comparison.") != 0) return false;
        printf("FTP plan: %s; different: %s\n", summary().c_str(), rowResult("different").c_str());
        assert(summary().find("Only entries shown by the FTP server") != std::string::npos);
        assert(rowResult("sub") == "Missing folder" && rowResult("sub/missing") == (checksum ? "Copy candidate" : "Missing local file"));
        assert(rowResult("keep") == "Keep on right");
        assert(rowResult("unlisted") == "Keep local: not listed on FTP");
        assert(rowResult("different") == (checksum ? "Conflict: review" : "Contents unchecked"));
        assert(summary().find(checksum ? "1 SHA-256 matches" : "2 size-only matches") != std::string::npos);
        select("sub/missing");
        if (!checksum) assert(!copyButton()->IsEnabled());
        assert(!confirm()->IsEnabled());
        return true;
      });
    }
    auto confirmDownload = [&] {
      Wait(dialog, "review FTP selection", [&] {
        return copyButton()->IsEnabled() && copyButton()->Invoke() == B_OK;
      });
      Wait(dialog, "confirm FTP source and local destination", [&] {
        if (!confirm()->IsEnabled()) return false;
        assert(detail().find(ftp) != std::string::npos && detail().find(local.string()) != std::string::npos);
        return confirm()->Invoke() == B_OK;
      });
    };
    confirmDownload();
    Wait(dialog, "one selected download", [&] {
      return !FolderCompareBusy() && rowResult("sub/missing").find("Copied:") == 0;
    });
    assert(ReadFile(local / "sub" / "missing") == "ftp" && !fs::exists(local / "spare"));
    Wait(dialog, "select stale, contested and truncated FTP files", [&] {
      for (const char *name : {"stale", "occupied", "short"}) select(name);
      return true;
    });
    std::ofstream(local / "occupied") << "new owner";
    confirmDownload();
    Wait(dialog, "rejected downloads", [&] {
      if (FolderCompareBusy() || rowResult("short").find("Skipped:") != 0) return false;
      assert(rowResult("stale").find("bytes changed") != std::string::npos);
      assert(rowResult("occupied").find("exists") != std::string::npos);
      printf("FTP outcomes: %s; %s; %s\n", rowResult("stale").c_str(), rowResult("occupied").c_str(), rowResult("short").c_str());
      return true;
    });
    assert(!fs::exists(local / "short") && !fs::exists(local / "stale") && !fs::exists(local / "spare"));
    assert(ReadFile(local / "occupied") == "new owner");
    for (const std::string folder : {"denied", "late"}) {
      Wait(dialog, "set FTP path for listing error", [&] {
        auto path = static_cast<BTextControl *>(dialog->FindView("compare left"));
        path->SetText((std::string(server) + "/" + folder).c_str());
        return true;
      });
      Wait(dialog, "old plan cleared before retry", [&] {
        return !table()->CountRows() && summary().find("Folders changed") != std::string::npos &&
               button("compare by hash")->Invoke() == B_OK;
      });
      Wait(dialog, "failed FTP listing is not an empty folder", [&] {
        if (FolderCompareBusy() || summary().find("Incomplete:") == std::string::npos ||
            summary().find("450") == std::string::npos) return false;
        assert(!copyButton()->IsEnabled());
        if (folder == "denied") assert(!table()->CountRows());
        else {
          assert(summary().find("provisional") != std::string::npos);
          assert(rowResult("not-empty") == "Not planned: review");
          assert(rowResult("keep") == "Not planned: review");
        }
        return true;
      });
    }
    assert(dialog->Lock());
    dialog->Quit();
    for (const auto &[name, bytes] : before) assert(ReadFile(local / name) == bytes);
    assert(ReadFile(local / "sub" / "missing") == "ftp");
    puts("PASS FTP panel > View > Compare folders: selected-only verified download, stale bytes, occupied target, short transfer and failed listings; original local bytes intact.");
  }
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
