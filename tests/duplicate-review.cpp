// SPDX-License-Identifier: MIT
#include "Common.h"
#include "DuplicateReview.h"
#include "MainWindow.h"
#include "SavedPlaces.h"
#include "SavedSearches.h"
#include <Application.h>
#include <Button.h>
#include <Entry.h>
#include <Node.h>
#include <TypeConstants.h>
#include <ListView.h>
#include <MenuBar.h>
#include <MenuItem.h>
#include <RadioButton.h>
#include <TextView.h>
#include <Window.h>
#include <cassert>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <map>
#include <thread>

namespace fs = std::filesystem;

static thread_local struct stat unreadable{};
extern "C" ssize_t __real_read(int, void *, size_t);
extern "C" ssize_t __wrap_read(int fd, void *buffer, size_t length) {
  struct stat st;
  if (unreadable.st_ino && fstat(fd, &st) == 0 && st.st_ino == unreadable.st_ino &&
      st.st_dev == unreadable.st_dev) {
    errno = EACCES;
    return -1;
  }
  return __real_read(fd, buffer, length);
}

// Independent of Listi's scanner: compare the tree's names, links, bytes and modification times.
static auto Inventory(const fs::path &root) {
  std::map<fs::path, std::pair<std::string, fs::file_time_type>> files;
  for (auto &entry : fs::recursive_directory_iterator(root)) {
    std::string content;
    if (entry.is_symlink()) content = "link:" + fs::read_symlink(entry.path()).string();
    else if (entry.is_regular_file()) {
      std::ifstream stream(entry.path(), std::ios::binary);
      content.assign(std::istreambuf_iterator<char>(stream), {});
    }
    files.emplace(entry.path(), std::make_pair(content, entry.last_write_time()));
  }
  return files;
}

template<class F> static void Wait(BWindow *window, const char *label, F ready) {
  printf("GUI: %s\n", label);
  for (int i = 0; i < 600; ++i) {
    assert(window->Lock());
    bool done = ready();
    window->Unlock();
    if (done) return;
    snooze(20000);
  }
  fprintf(stderr, "Timed out: %s\n", label);
  abort();
}

static void CheckPhotoSidecars(const fs::path &root) {
  fs::create_directories(root / "A");
  fs::create_directory(root / "B");
  const auto first = root / "A/Frame.dng", second = root / "B/Frame.JPG";
  const auto a = root / "A/Frame.XmP", b = root / "B/Frame.xmp";
  std::ofstream(first) << "image payload"; std::ofstream(second) << "image payload";
  std::ofstream(a) << "edits A"; std::ofstream(b) << "edits B";
  std::ofstream(root / "B/frame.xmp") << "distractor";
  auto comparison = [&] {
    auto review = Listi::ReviewDuplicates({root.string()});
    for (const auto &group : review.groups)
      for (const auto &file : group)
        if (file.path == second.string()) return file.xmpComparison;
    return std::string();
  };
  assert(comparison() == "bytes differ from reference: " + b.string());
  std::ofstream(b) << "edits A";
  assert(comparison() == "bytes match reference: " + b.string());
  fs::create_symlink(a, root / "B/Frame.XMP");
  assert(comparison().find("not verified: multiple") == 0);
  fs::remove(b);
  assert(comparison().find("not verified:") == 0);
  fs::remove(root / "B/Frame.XMP");
  assert(comparison() == "none found");
  puts("PASS photo XMP bytes, mixed extension case, distinct stem, missing, ambiguous and link sidecars.");
}

static void CheckFolderCoverage(const fs::path &root) {
  const auto source = root / "source", archive = root / "archive";
  fs::create_directories(source / "Album" / "Edits");
  fs::create_directories(archive);
  std::ofstream(source / "Album" / "photo") << "picture";
  std::ofstream(source / "Album" / "Edits" / "sidecar") << "edits";
  std::ofstream(source / "index") << "local index";
  std::ofstream(archive / "renamed") << "picture";
  const auto uncertain = archive / "unreadable";
  std::ofstream(uncertain) << "other";
  const auto coverage = [&] { return Listi::ReviewArchiveCoverage({source.string(), archive.string()}, {}); };
  const auto complete = coverage();
  assert(complete.find("Album/: 1 matched, 1 without a content match, 0 unknown.") != std::string::npos);
  assert(complete.find("./: 0 matched, 1 without a content match, 0 unknown.") != std::string::npos);
  assert(stat(uncertain.c_str(), &unreadable) == 0);
  const auto incomplete = coverage();
  unreadable = {};
  assert(incomplete.find("Incomplete archive:") != std::string::npos);
  assert(incomplete.find("Album/: 1 matched, 0 without a content match, 1 unknown.") != std::string::npos);
  assert(incomplete.find("./: 0 matched, 0 without a content match, 1 unknown.") != std::string::npos);
  puts("PASS per-folder coverage: nested sidecar, direct root file and unreadable archive.");
}

static void Exercise(BApplication &app) {
  char scratch[] = "/boot/home/listi-duplicates-XXXXXX";
  assert(mkdtemp(scratch));
  auto root = fs::canonical(scratch);
  auto left = root / "left", nested = left / "nested", right = root / "right";
  fs::create_directories(nested);
  fs::create_directory(right);
  const auto a = nested / "one.bin", b = right / "renamed";
  for (auto &path : {a, b}) std::ofstream(path, std::ios::binary).write("a\0b\377", 4);
  std::ofstream(left / "different", std::ios::binary).write("a\0b!", 4);
  std::ofstream(right / "unique") << "unique";
  fs::create_symlink(a, left / "link");
  const auto nameA = nested / "Notes.txt", nameB = right / "Notes.txt";
  std::ofstream(nameA) << "first name match";
  std::ofstream(nameB) << "second name match, different size";
  std::ofstream(right / "notes.txt") << "lowercase";
  std::ofstream(left / "Notes.TXT") << "other extension case";
  const auto extra = root / "extra";
  fs::create_directory(extra);
  const auto firstFive = left / "five-a", secondFive = extra / "five-b";
  std::ofstream(firstFive) << "hello";
  std::ofstream(secondFive) << "world";
  const auto firstEmpty = nested / "empty-a", secondEmpty = extra / "empty-b";
  std::ofstream{firstEmpty};
  std::ofstream{secondEmpty};
  auto attribute = [](const fs::path &path, const char *name, type_code type, const char *value) {
    BNode node(path.c_str());
    assert(node.InitCheck() == B_OK && node.WriteAttr(name, type, 0, value, 4) == 4);
  };
  attribute(a, "QA:status", B_STRING_TYPE, "old");
  attribute(b, "QA:status", B_STRING_TYPE, "new");
  attribute(a, "QA:typed", B_RAW_TYPE, "old");
  attribute(b, "QA:typed", B_STRING_TYPE, "old");
  attribute(a, "QA:only", B_STRING_TYPE, "one");
  attribute(b, "QA:extra", B_STRING_TYPE, "one");
  for (const auto &path : {firstEmpty, secondEmpty}) attribute(path, "QA:control", B_STRING_TYPE, "one");
  const auto before = Inventory(root);

  BrowserRequest request;
  request.localLayout = true;
  request.path = nested.string();
  auto *browser = CreateMainWindow(Preferences{}, BMessenger{}, {}, false, {}, false, request);
  browser->Show();
  Wait(browser, "View menu", [&] {
    auto *bar = dynamic_cast<BMenuBar *>(browser->FindView("menu"));
    assert(bar);
    BMenuItem *item = nullptr;
    for (int32 i = 0; i < bar->CountItems(); ++i) {
      auto *menu = bar->ItemAt(i)->Submenu();
      if (menu && std::string(menu->Name()) == "View")
        item = menu->FindItem(Listi::kFindDuplicates);
    }
    assert(item && item->IsEnabled());
    return static_cast<BInvoker *>(item)->Invoke() == B_OK;
  });
  auto findWindow = [&](const char *title) -> BWindow * {
    for (int32 i = 0; i < app.CountWindows(); ++i) {
      auto *w = app.WindowAt(i);
      if (w && std::string(w->Title()) == title) return w;
    }
    return nullptr;
  };
  BWindow *review = nullptr, *picker = nullptr;
  Wait(browser, "review window", [&] { return (review = findWindow("Find duplicate files")); });
  auto roots = [&] { return static_cast<BListView *>(review->FindView("duplicate folders")); };
  Wait(review, "initial folder", [&] {
    assert(roots()->CountItems() == 1);
    return nested == static_cast<BStringItem *>(roots()->ItemAt(0))->Text();
  });
  int count = 1;
  auto chooseFolder = [&](const fs::path &path) {
    Wait(review, "open folder picker", [&] {
      return static_cast<BButton *>(review->FindView("add duplicate folders"))->Invoke() == B_OK;
    });
    Wait(review, "folder picker", [&] {
      picker = findWindow("Choose folders to scan");
      return picker && !picker->IsHidden();
    });
    Wait(picker, "choose current directory", [&] {
      entry_ref ref;
      assert(get_ref_for_path(path.c_str(), &ref) == B_OK);
      BMessage enter(B_REFS_RECEIVED); // Tracker's directory double-click.
      assert(enter.AddRef("refs", &ref) == B_OK);
      picker->MessageReceived(&enter);
      auto *confirm = picker->DefaultButton();
      assert(confirm && confirm->IsEnabled());
      return confirm->Invoke() == B_OK;
    });
    ++count;
    Wait(review, "chosen directory", [&] {
      if (roots()->CountItems() != count) return false;
      assert(path == static_cast<BStringItem *>(roots()->ItemAt(count - 1))->Text());
      return true;
    });
    Wait(picker, "dismissed picker", [&] { return picker->IsHidden(); });
  };
  chooseFolder(left);
  chooseFolder(right);
  auto radio = [&](const char *viewName) {
    auto *button = dynamic_cast<BRadioButton *>(review->FindView(viewName));
    assert(button);
    return button;
  };
  auto scan = [&] {
    Wait(review, "start scan", [&] {
      auto *button = static_cast<BButton *>(review->FindView("scan duplicate folders"));
      return button->IsEnabled() && button->Invoke() == B_OK;
    });
  };
  auto changeMode = [&](const char *viewName) {
    Wait(review, "choose match mode", [&] {
      auto *button = radio(viewName);
      assert(button->IsEnabled() && button->Value() == B_CONTROL_OFF);
      button->MakeFocus(true);
      button->KeyDown(" ", 1);
      return true;
    });
    Wait(review, "mode changed, old report cleared before Scan", [&] {
      auto *report = static_cast<BTextView *>(review->FindView("duplicate results"));
      return radio(viewName)->Value() == B_CONTROL_ON &&
             std::string(report->Text()).find(root.string()) == std::string::npos;
    });
  };
  Wait(review, "verified contents is the default", [&] {
    return radio("duplicate contents")->Value() == B_CONTROL_ON &&
           radio("duplicate exact name")->Value() == B_CONTROL_OFF;
  });
  scan();
  Wait(review, "verified group", [&] {
    auto *report = static_cast<BTextView *>(review->FindView("duplicate results"));
    std::string text = report->Text();
    if (text.find("verified by SHA-256") == std::string::npos) return false;
    puts(text.c_str());
    assert(!report->IsEditable() && text.find("Group 1 · 2 paths · 4 bytes each") != std::string::npos);
    assert(text.find("Group 2") == std::string::npos && text.find("Incomplete") == std::string::npos);
    for (auto &match : {a, b}) {
      struct stat st;
      struct tm local;
      char modified[32];
      assert(stat(match.c_str(), &st) == 0 && localtime_r(&st.st_mtime, &local));
      assert(strftime(modified, sizeof(modified), "%Y-%m-%d %H:%M:%S", &local));
      const auto at = text.find(match.string() + "    Modified: " + modified);
      assert(at != std::string::npos && text.find(match.string(), at + 1) == std::string::npos);
    }
    const auto different = text.substr(text.find(b.string()));
    assert(different.find("BFS attributes: differ from reference:") != std::string::npos);
    for (const char *detail : {"QA:status (value differs)", "QA:typed (type differs)",
                               "QA:only (missing)", "QA:extra (additional)"})
      assert(different.find(detail) != std::string::npos);
    for (auto &excluded : {left / "different", right / "unique", left / "link", nameA, nameB})
      assert(text.find(excluded.string()) == std::string::npos);
    return true;
  });
  changeMode("duplicate exact name");
  scan();
  Wait(review, "exact name groups, not verified contents", [&] {
    auto *report = static_cast<BTextView *>(review->FindView("duplicate results"));
    const std::string text = report->Text();
    if (text.find("Contents were not compared") == std::string::npos ||
        text.find(nameA.string()) == std::string::npos) return false;
    puts(text.c_str());
    assert(!report->IsEditable() && text.find("verified by SHA-256") == std::string::npos);
    for (const auto &path : {nameA, nameB}) {
      const auto at = text.find(path.string());
      assert(at != std::string::npos && text.find(path.string(), at + 1) == std::string::npos);
      const auto line = text.substr(at, text.find('\n', at) - at);
      assert(line.find(std::to_string(fs::file_size(path)) + " bytes") != std::string::npos);
    }
    for (const auto &path : {a, b, right / "notes.txt", left / "Notes.TXT", left / "link"})
      assert(text.find(path.string()) == std::string::npos);
    return true;
  });
  chooseFolder(extra);
  changeMode("duplicate size");
  scan();
  Wait(review, "matching byte counts without verifying contents", [&] {
    auto *report = static_cast<BTextView *>(review->FindView("duplicate results"));
    const std::string text = report->Text();
    if (text.find("same-size groups.") == std::string::npos) return false;
    puts(text.c_str());
    assert(!report->IsEditable() && text.find("Contents were not compared.") != std::string::npos);
    assert(text.find("verified by SHA-256") == std::string::npos && text.find("Incomplete") == std::string::npos);
    assert(text.find("3 same-size groups.") == 0);
    auto checkGroup = [&](const char *header, std::initializer_list<fs::path> paths) {
      const auto pos = text.find(header);
      assert(pos != std::string::npos);
      const auto group = text.substr(pos, text.find("\n\nGroup ", pos) - pos);
      for (const auto &path : paths) {
        const auto at = text.find(path.string());
        assert(group.find(path.string()) != std::string::npos &&
               text.find(path.string(), at + 1) == std::string::npos);
      }
    };
    checkGroup("2 paths · 0 bytes each", {firstEmpty, secondEmpty});
    checkGroup("2 paths · 5 bytes each", {firstFive, secondFive});
    checkGroup("3 paths · 4 bytes each", {a, b, left / "different"});
    for (const auto &path : {right / "unique", left / "link", nameA, nameB})
      assert(text.find(path.string()) == std::string::npos);
    return true;
  });
  changeMode("duplicate contents");
  scan();
  Wait(review, "new SHA-256 scan excludes size-only and name-only matches", [&] {
    const std::string text = static_cast<BTextView *>(review->FindView("duplicate results"))->Text();
    return text.find("verified by SHA-256") != std::string::npos &&
           text.find(a.string()) != std::string::npos && text.find(b.string()) != std::string::npos &&
           text.find(firstEmpty.string()) != std::string::npos && text.find(secondEmpty.string()) != std::string::npos &&
           text.find("BFS attributes: match reference") != std::string::npos &&
           text.find(firstFive.string()) == std::string::npos && text.find(secondFive.string()) == std::string::npos &&
           text.find((left / "different").string()) == std::string::npos &&
           text.find(nameA.string()) == std::string::npos && text.find(nameB.string()) == std::string::npos;
  });
  assert(before == Inventory(root));
  assert(review->Lock());
  review->Quit();
  assert(browser->Lock());
  browser->Quit();
  puts("PASS View menu, two native folder selections and Scan: two different names, overlap, equal-size nonmatch, unique file, symlink; inventory unchanged.");

  std::vector<std::string> scope{left.string(), nested.string(), right.string()};
  assert(stat(a.c_str(), &unreadable) == 0);
  auto denied = Listi::ReviewDuplicates(scope);
  assert(denied.groups.empty() && denied.skipped == 1 && denied.firstIssue.find(a.string()) != std::string::npos);
  unreadable = {};
  scope.push_back((root / "missing").string());
  auto missing = Listi::ReviewDuplicates(scope);
  assert(missing.groups.size() == 1 && missing.skipped == 1);
  auto named = Listi::ReviewDuplicates(scope, {}, Listi::DuplicateMode::ExactName);
  assert(named.groups.size() == 1 && named.groups.front().size() == 2 &&
         named.skipped == 1 && named.firstIssue.find("missing") != std::string::npos);
  scope.pop_back();

  std::ofstream(left / "later-a") << "different!";
  std::ofstream(right / "later-b") << "different?";
  Listi::TransferControl control;
  size_t bytes = 0;
  bool replaced = false;
  control.progress = [&](uint64_t n) {
    bytes += n;
    if (!replaced && bytes > 12) {
      std::ofstream(root / "replacement") << "nope";
      fs::rename(root / "replacement", a);
      replaced = true;
    }
  };
  auto changed = Listi::ReviewDuplicates(scope, control);
  assert(replaced && bytes == 32 && changed.groups.empty() && changed.skipped == 1);
  control.proceed = [] { return false; };
  try { Listi::ReviewDuplicates(scope, control); assert(false); }
  catch (const Listi::Cancelled &) {}
  try { Listi::ReviewDuplicates(scope, control, Listi::DuplicateMode::ExactName); assert(false); }
  catch (const Listi::Cancelled &) {}
  puts("PASS exact-name review: unequal bytes and sizes, case-sensitive entire filename, full paths, overlap, read-only inventory, mode reset, missing root and cancellation.");
  puts("PASS unreadable content, missing folder, replacement after hashing, unique-size file not read, cancellation.");
  CheckPhotoSidecars(root / "sidecars");
  CheckFolderCoverage(root / "coverage");
  fs::remove_all(root);
}

int main() {
  setvbuf(stdout, nullptr, _IOLBF, 0);
  BApplication app("application/x-vnd.Listi-duplicate-review-test");
  std::thread test([&] {
    Exercise(app);
    app.PostMessage(B_QUIT_REQUESTED);
  });
  app.Run();
  test.join();
}
