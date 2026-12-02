// SPDX-License-Identifier: MIT
#include "Common.h"
#include "PhotoFixture.h"
#include "MainWindow.h"
#include "PanelTools.h"
#include "Pane.h"
#include <Application.h>
#include <Button.h>
#include <CheckBox.h>
#include <ColumnTypes.h>
#include <MenuBar.h>
#include <MenuItem.h>
#include <Node.h>
#include <StringView.h>
#include <TextControl.h>
#include <Window.h>
#include <cassert>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <fs_attr.h>
#include <iterator>
#include <sys/stat.h>
#include <utime.h>

namespace fs = std::filesystem;
namespace {
void SetDate(const fs::path &file, int year, int month, int day) {
  struct tm local {};
  local.tm_year = year - 1900;
  local.tm_mon = month - 1;
  local.tm_mday = day;
  local.tm_hour = 12;
  local.tm_isdst = -1;
  utimbuf times {};
  times.actime = times.modtime = mktime(&local);
  assert(times.modtime != -1 && utime(file.c_str(), &times) == 0);
}
std::string Read(const fs::path &file) {
  std::ifstream stream(file, std::ios::binary);
  assert(stream);
  return {std::istreambuf_iterator<char>(stream), {}};
}
constexpr char kBulkAttribute[] = "Listi:bulk-rename-test";
struct FileContents {
  std::string bytes;
  int32 attribute;
  time_t modified;
};

struct stat FileStat(const fs::path &file) {
  struct stat state{};
  assert(stat(file.c_str(), &state) == 0);
  return state;
}

void VerifyFile(const fs::path &file, const FileContents &expected) {
  assert(Read(file) == expected.bytes);
  BNode node(file.c_str());
  attr_info info{};
  int32 value = 0;
  assert(node.GetAttrInfo(kBulkAttribute, &info) == B_OK &&
         info.type == B_INT32_TYPE && info.size == sizeof(value));
  assert(node.ReadAttr(kBulkAttribute, B_INT32_TYPE, 0, &value,
                       sizeof(value)) == sizeof(value) && value == expected.attribute);
  assert(FileStat(file).st_mtime == expected.modified);
}

void WriteFixture(const fs::path &file, const FileContents &contents) {
  std::ofstream(file, std::ios::binary) << contents.bytes;
  BNode node(file.c_str());
  assert(node.WriteAttr(kBulkAttribute, B_INT32_TYPE, 0, &contents.attribute,
                        sizeof(contents.attribute)) == sizeof(contents.attribute));
  utimbuf times{contents.modified, contents.modified};
  assert(utime(file.c_str(), &times) == 0);
  VerifyFile(file, contents);
}

// The caller holds the window lock. Let its looper deliver real control events.
template <class F> void Wait(BWindow &window, const char *step, F ready) {
  for (int i = 0; i < 500; ++i) {
    if (ready()) return;
    window.Unlock();
    snooze(20000);
    assert(window.Lock());
  }
  fprintf(stderr, "Timed out: %s\n", step);
  for (const char *key : {"question", "history", "status"})
    if (auto view = dynamic_cast<BTextView *>(window.FindView(key)))
      fprintf(stderr, "%s: %s\n", key, view->Text());
  abort();
}
template <class T> T *Control(BWindow &window, const char *name) {
  auto control = dynamic_cast<T *>(window.FindView(name));
  if (!control || control->IsHidden()) fprintf(stderr, "Missing visible control: %s / %s\n", window.Title(), name);
  assert(control && !control->IsHidden());
  return control;
}
BButton *FindButton(BView &view, const char *label) {
  auto button = dynamic_cast<BButton *>(&view);
  if (button && !button->IsHidden() && !strcmp(button->Label(), label)) return button;
  for (int i = 0; i < view.CountChildren(); ++i)
    if (auto found = FindButton(*view.ChildAt(i), label)) return found;
  return nullptr;
}
void Click(BWindow &window, const char *label) {
  BButton *button = nullptr;
  if (auto question = window.FindView("question"))
    button = FindButton(*question->Parent(), label);
  else
    for (int i = 0; i < window.CountChildren() && !button; ++i)
      button = FindButton(*window.ChildAt(i), label);
  if (!button) fprintf(stderr, "Missing button: %s / %s\n", window.Title(), label);
  assert(button && button->IsEnabled() && button->Invoke() == B_OK);
}
void EnableDate(BWindow &window, const char *control = "expand rename date") {
  auto check = Control<BCheckBox>(window, control);
  assert(check->Value() == B_CONTROL_OFF);
  check->SetValue(B_CONTROL_ON);
  assert(check->Invoke() == B_OK);
}
}

int main() {
  setvbuf(stdout, nullptr, _IOLBF, 0);
  BApplication app("application/x-vnd.Listi-RenameDateTest");
  char pattern[] = "/boot/home/Listi-rename-date-XXXXXX";
  assert(mkdtemp(pattern));
  const fs::path folder(pattern);
  const std::string payload("r\0s", 3);
  const auto first = folder / "alpha.txt", second = folder / "beta.txt";
  std::ofstream(first, std::ios::binary) << payload;
  std::ofstream(second) << "beta bytes";
  SetDate(first, 2004, 2, 29);
  SetDate(second, 2019, 12, 31);

  Preferences prefs;
  prefs.workspace = Workspace::tviskipt;
  prefs.operationsInWindow = false;
  BrowserRequest request;
  request.path = pattern;
  auto browser = CreateMainWindow(prefs, {}, {}, false, {}, false, request);
  browser->Show();
  assert(browser->Lock());
  auto &pane = Control<Listi::PanelTools>(*browser, "first panel tools")->Files();
  auto open = [&](uint32 action, const char *match, size_t count) {
    // A queued job completion and the directory monitor can both reload the
    // pane. Select only after the listing has stayed ready through its debounce.
    int64 revision = -1;
    bigtime_t stableSince = system_time();
    Wait(*browser, "settled directory before selection", [&] {
      if (pane.IsScanning() || pane.SelectionRevision() != revision) {
        revision = pane.SelectionRevision();
        stableSince = system_time();
      }
      return revision >= 0 && system_time() - stableSince > 350000;
    });
    Wait(*browser, "select current local entries", [&] {
      if (pane.IsScanning() || folder != pane.Path()) return false;
      pane.Activate();
      return pane.MatchPattern(match, true) == count && pane.Selected().size() == count;
    });
    fprintf(stderr, "invoke 0x%08x at %s scanning=%d selection:", unsigned(action), pane.Path(), pane.IsScanning());
    for (const auto &path : pane.Selected()) fprintf(stderr, " [%s]", path.c_str());
    fprintf(stderr, "\n");
    browser->MenusBeginning();
    auto item = Control<BMenuBar>(*browser, "menu")->FindItem(action);
    assert(item && item->IsEnabled() && static_cast<BInvoker *>(item)->Invoke() == B_OK);
  };
  auto openBatch = [&](const char *match, size_t count) {
    open(kBulkRename, match, count);
    BWindow *dialog = nullptr;
    Wait(*browser, "Files > Bulk rename", [&] {
      for (int i = 0; i < app.CountWindows(); ++i) {
        auto w = app.WindowAt(i);
        if (w && !strcmp(w->Title(), "Listi: Bulk rename")) dialog = w;
      }
      return dialog != nullptr;
    });
    assert(dialog->Lock());
    return dialog;
  };
  auto closeBatch = [&](BWindow &dialog, const char *action) {
    BMessenger messenger(&dialog);
    Click(dialog, action);
    dialog.Unlock();
    Wait(*browser, "bulk dialog closed", [&] { return !messenger.IsValid(); });
  };
  auto waitForResult = [&](const char *expected, bool failed = false) {
    Wait(*browser, expected, [&] {
      auto operations = browser->FindView("operations");
      auto summary = operations
                         ? dynamic_cast<BStringView *>(operations->FindView("summary"))
                         : nullptr;
      if (!summary)
        return false;
      const std::string text(summary->Text());
      return text.find(expected) == 0 &&
             (!failed || text.find(", 0 errors") == std::string::npos);
    });
  };
  auto undo = [&](int changed) {
    auto item = Control<BMenuBar>(*browser, "menu")->FindItem(kUndoBulkRename);
    assert(item);
    Wait(*browser, "Files > Undo last bulk rename enabled", [&] {
      browser->MenusBeginning();
      return item->IsEnabled();
    });
    assert(static_cast<BInvoker *>(item)->Invoke() == B_OK);
    const auto expected = "Undo bulk rename: " + std::to_string(changed) +
                          " completed, 0 skipped, 0 errors";
    waitForResult(expected.c_str());
    browser->MenusBeginning();
    assert(!item->IsEnabled());
  };
  auto batch = openBatch("*.txt", 2);
  auto prefix = Control<BTextControl>(*batch, "Prefix:");
  prefix->SetText("{mtime}-");
  EnableDate(*batch);
  Click(*batch, "Update preview");
  Wait(*batch, "two dated preview rows", [&] {
    auto list = Control<BColumnListView>(*batch, "rename preview");
    std::map<std::string, std::string> names;
    for (int i = 0; i < list->CountRows(); ++i) {
      auto row = list->RowAt(i);
      names[static_cast<BStringField *>(row->GetField(0))->String()] =
          static_cast<BStringField *>(row->GetField(1))->String();
    }
    return names["alpha.txt"] == "2004-02-29-alpha.txt" && names["beta.txt"] == "2019-12-31-beta.txt";
  });
  closeBatch(*batch, "Close");
  assert(Read(first) == payload && Read(second) == "beta bytes");
  puts("PASS Files > Bulk rename: 2004-02-29-alpha.txt and 2019-12-31-beta.txt; closing leaves originals");

  auto editDate = [&](const char *name, const std::string &pattern, const char *control) {
    open(kRename, name, 1);
    Wait(*browser, "Files > Rename", [&] { return browser->FindView("expand rename date"); });
    auto prompt = browser->FindView("question")->Parent();
    BTextControl *field = nullptr;
    for (int i = 0; i < prompt->CountChildren() && !field; ++i)
      field = dynamic_cast<BTextControl *>(prompt->ChildAt(i));
    assert(field && !field->IsHidden());
    assert(!strcmp(field->Text(), name));
    field->SetText(pattern.c_str());
    EnableDate(*browser, control);
  };
  auto prepare = [&](const char *name, const char *expected) {
    editDate(name, "{mtime}-" + std::string(name), "expand rename date");
    Wait(*browser, "expanded inline preview", [&] {
      return Control<BStringView>(*browser, "date name preview")->Text() == std::string("New name: ") + expected;
    });
  };
  const char *dated = "2004-02-29-alpha.txt";
  prepare("alpha.txt", dated);
  Click(*browser, "Cancel");
  Wait(*browser, "cancel", [&] { return !browser->FindView("question"); });
  assert(!fs::exists(folder / dated) && Read(first) == payload);
  puts("PASS Cancel after dated preview: source unchanged, no destination");

  prepare("alpha.txt", dated);
  std::ofstream(folder / dated) << "other writer";
  Click(*browser, "Rename");
  Wait(*browser, "occupied name refused", [&] {
    auto hint = Control<BStringView>(*browser, "date name preview");
    return strstr(hint->Text(), "already exists") != nullptr;
  });
  assert(Read(folder / dated) == "other writer" && Read(first) == payload);
  puts("PASS destination occupied after preview: refused, both byte sequences intact");
  Click(*browser, "Cancel");
  Wait(*browser, "cancel conflict", [&] { return !browser->FindView("question"); });
  assert(fs::remove(folder / dated));

  prepare("alpha.txt", dated);
  SetDate(first, 2004, 3, 1);
  Click(*browser, "Rename");
  Wait(*browser, "stale date refused", [&] {
    auto history = dynamic_cast<BTextView *>(browser->FindView("history"));
    return history && strstr(history->Text(), "File modification date changed");
  });
  assert(!fs::exists(folder / dated) && Read(first) == payload);
  SetDate(first, 2004, 2, 29);
  puts("PASS modification date changed after preview: no stale name submitted");

  auto confirm = [&](const char *name, const char *expected, const std::string &bytes) {
    prepare(name, expected);
    Click(*browser, "Rename");
    Wait(*browser, "confirmed name on disk", [&] { return fs::exists(folder / expected); });
    assert(!fs::exists(folder / name) && Read(folder / expected) == bytes);
    printf("PASS confirmed %s -> %s; exact source bytes retained\n", name, expected);
  };
  confirm("alpha.txt", dated, payload);
  confirm("beta.txt", "2019-12-31-beta.txt", "beta bytes");
  std::string metadata(PhotoFixture::exif, sizeof(PhotoFixture::exif) - 1);
  const auto photo = folder / "camera.JPG", target = folder / "2026-01-02-camera.JPG";
  const auto jpeg = PhotoFixture::Jpeg(metadata);
  const auto save = [&](const std::string &bytes) {
    std::ofstream(photo, std::ios::binary) << bytes;
    SetDate(photo, 1998, 7, 3);
  };
  auto previewPhoto = [&](const char *expected) {
    editDate("camera.JPG", "{exifdate}-camera.JPG", "expand capture date");
    Wait(*browser, "EXIF date preview or explicit refusal", [&] {
      return strstr(Control<BStringView>(*browser, "date name preview")->Text(), expected);
    });
  };
  auto cancel = [&] {
    Click(*browser, "Cancel");
    Wait(*browser, "cancel EXIF rename", [&] { return !browser->FindView("question"); });
  };
  auto invalid = metadata;
  invalid.replace(invalid.find("2026:01:02"), 10, "2026:02:30");
  for (const auto &bytes : {PhotoFixture::Jpeg("no EXIF"), PhotoFixture::Jpeg(invalid)}) {
    save(bytes);
    previewPhoto("No valid JPEG EXIF DateTimeOriginal");
    Click(*browser, "Rename");
    cancel();
    assert(Read(photo) == bytes && !fs::exists(target));
  }
  puts("PASS missing and invalid DateTimeOriginal: reason shown, no rename or fallback");
  save(jpeg);
  previewPhoto("New name: 2026-01-02-camera.JPG");
  cancel();
  assert(Read(photo) == jpeg && !fs::exists(target));
  previewPhoto("New name: 2026-01-02-camera.JPG");
  std::ofstream(target) << "occupied";
  Click(*browser, "Rename");
  Wait(*browser, "occupied EXIF target", [&] {
    return strstr(Control<BStringView>(*browser, "date name preview")->Text(), "already exists");
  });
  cancel();
  assert(Read(photo) == jpeg && Read(target) == "occupied");
  assert(fs::remove(target));
  previewPhoto("New name: 2026-01-02-camera.JPG");
  save(PhotoFixture::Jpeg(invalid));
  Click(*browser, "Rename");
  Wait(*browser, "changed EXIF refused", [&] {
    auto history = dynamic_cast<BTextView *>(browser->FindView("history"));
    return history && strstr(history->Text(), "EXIF capture date changed");
  });
  assert(Read(photo) == PhotoFixture::Jpeg(invalid) && !fs::exists(target));
  save(jpeg);
  previewPhoto("New name: 2026-01-02-camera.JPG");
  Click(*browser, "Rename");
  Wait(*browser, "renamed JPEG", [&] { return fs::exists(target); });
  assert(!fs::exists(photo) && Read(target) == jpeg);
  puts("PASS Files > Rename: capture 2026-01-02, mtime 1998-07-03, camera.JPG -> 2026-01-02-camera.JPG, exact JPEG bytes; cancel, collision and stale capture preserved");
  // Exercise the Files menu with four selected paths and an unrelated occupant.
  auto earlier = metadata;
  earlier.replace(earlier.find("2026:01:02"), 10, "2000:02:29");
  const std::map<std::string, std::string> images{
      {"cam-first.JPG", jpeg}, {"cam-early.JPG", PhotoFixture::Jpeg(earlier)},
      {"cam-missing.JPG", PhotoFixture::Jpeg("no EXIF")},
      {"cam-bad.JPG", PhotoFixture::Jpeg(invalid)}};
  for (const auto &[name, bytes] : images) {
    std::ofstream(folder / name, std::ios::binary) << bytes;
    SetDate(folder / name, 1998, 7, 3);
  }
  batch = openBatch("cam-*.JPG", images.size());
  auto rows = Control<BColumnListView>(*batch, "rename preview");
  auto rowMatches = [&](const char *source, const char *proposed, const char *status) {
    for (int i = 0; i < rows->CountRows(); ++i) {
      auto row = rows->RowAt(i);
      auto field = [&](int col) { return static_cast<BStringField *>(row->GetField(col))->String(); };
      if (!strcmp(field(0), source))
        return !strcmp(field(1), proposed) && strstr(field(2), status) != nullptr;
    }
    return false;
  };
  Control<BTextControl>(*batch, "Suffix:")->SetText("-{exifdate}");
  Click(*batch, "Update preview");
  Wait(*batch, "EXIF token is literal until enabled", [&] {
    return rowMatches("cam-first.JPG", "cam-first-{exifdate}.JPG", "Valid name");
  });
  EnableDate(*batch, "expand capture date");
  Click(*batch, "Update preview");
  Wait(*batch, "per-file capture dates and row-specific failures", [&] {
    return rows->CountRows() == 4 &&
        rowMatches("cam-first.JPG", "cam-first-2026-01-02.JPG", "Valid name") &&
        rowMatches("cam-early.JPG", "cam-early-2000-02-29.JPG", "Valid name") &&
        rowMatches("cam-missing.JPG", "", "No valid JPEG EXIF DateTimeOriginal") &&
        rowMatches("cam-bad.JPG", "", "No valid JPEG EXIF DateTimeOriginal");
  });
  const auto occupied = folder / "cam-early-2000-02-29.JPG";
  assert(!fs::exists(occupied));
  std::ofstream(occupied) << "not selected";
  Click(*batch, "Update preview");
  Wait(*batch, "occupied EXIF result on the affected row", [&] {
    return rowMatches("cam-early.JPG", "cam-early-2000-02-29.JPG", "already exists") &&
        rowMatches("cam-first.JPG", "cam-first-2026-01-02.JPG", "Valid name") &&
        !Control<BButton>(*batch, "apply-rename")->IsEnabled();
  });
  closeBatch(*batch, "Close");
  assert(!fs::exists(folder / "cam-first-2026-01-02.JPG") && Read(occupied) == "not selected");
  for (const auto &[name, bytes] : images) assert(Read(folder / name) == bytes);
  puts("PASS Files > Bulk rename: four rows, common mtime 1998-07-03, capture suffixes 2026-01-02 and 2000-02-29; missing and invalid rows blocked, refreshed collision distinguished, originals and occupant unchanged");
  const std::map<std::string, FileContents> originals{
      {"graph-a", {payload, 11, 1000000000}},
      {"graph-b", {"beta", 22, 1000100000}},
      {"graph-c", {"gamma", 33, 1000200000}},
      {"graph-d", {"delta", 44, 1000300000}},
      {"graph-keep", {"unchanged", 55, 1000400000}}};
  for (const auto &[name, contents] : originals)
    WriteFixture(folder / name, contents);
  const auto untouched = FileStat(folder / "graph-keep");
  auto verifyUntouched = [&] {
    const auto state = FileStat(folder / "graph-keep");
    assert(state.st_dev == untouched.st_dev && state.st_ino == untouched.st_ino);
    VerifyFile(folder / "graph-keep", originals.at("graph-keep"));
  };
  batch = openBatch("graph-*", originals.size());
  rows = Control<BColumnListView>(*batch, "rename preview");
  auto overrideName = [&](const char *source, const char *newName) {
    BRow *selected = nullptr;
    for (int i = 0; i < rows->CountRows(); ++i) {
      auto row = rows->RowAt(i);
      if (!strcmp(static_cast<BStringField *>(row->GetField(0))->String(), source))
        selected = row;
    }
    assert(selected);
    rows->DeselectAll();
    rows->SetFocusRow(selected, true);
    rows->SelectionChanged();
    auto field = Control<BTextControl>(*batch, "row-name");
    auto reset = Control<BButton>(*batch, "reset-row-name");
    Wait(*batch, "selected source in row editor", [&] {
      // The previous row's override can equal this source (A -> B in a swap).
      // Only the newly selected, untouched row has Use rules disabled.
      return rows->CurrentSelection() == selected && field->IsEnabled() &&
             !strcmp(field->Text(), source) && !reset->IsEnabled();
    });
    field->SetText(newName);
    Click(*batch, "Set name");
    Wait(*batch, "manual override reflected in preview", [&] {
      return rowMatches(source, newName, "");
    });
  };
  overrideName("graph-a", "graph-b");
  overrideName("graph-b", "graph-a");
  overrideName("graph-c", "graph-d");
  overrideName("graph-d", "graph-end");
  assert(rowMatches("graph-keep", "graph-keep", "Unchanged"));
  closeBatch(*batch, "Apply rename");
  waitForResult("Bulk rename: 4 completed, 0 skipped, 0 errors");
  VerifyFile(folder / "graph-b", originals.at("graph-a"));
  VerifyFile(folder / "graph-a", originals.at("graph-b"));
  VerifyFile(folder / "graph-d", originals.at("graph-c"));
  VerifyFile(folder / "graph-end", originals.at("graph-d"));
  verifyUntouched();
  assert(!fs::exists(folder / "graph-c"));
  undo(4);
  for (const auto &[name, contents] : originals)
    VerifyFile(folder / name, contents);
  assert(!fs::exists(folder / "graph-end"));
  verifyUntouched();
  puts("PASS Files > Bulk rename and Undo: swap and chain via manual overrides; exact bytes, BFS attributes and modification times");

  auto graphPrefix = [&](const char *value) {
    batch = openBatch("graph-*", originals.size());
    rows = Control<BColumnListView>(*batch, "rename preview");
    Control<BTextControl>(*batch, "Prefix:")->SetText(value);
    Click(*batch, "Update preview");
    Wait(*batch, "valid graph prefix preview", [&] {
      return Control<BButton>(*batch, "apply-rename")->IsEnabled();
    });
  };
  graphPrefix("late-");
  const auto late = folder / "late-graph-b";
  const FileContents occupant{"unrelated", 66, 1000500000};
  WriteFixture(late, occupant);
  closeBatch(*batch, "Apply rename");
  waitForResult("Bulk rename: 0 completed", true);
  VerifyFile(late, occupant);
  for (const auto &[name, contents] : originals) {
    VerifyFile(folder / name, contents);
    if (name != "graph-b")
      assert(!fs::exists(folder / ("late-" + name)));
  }
  puts("PASS occupied after preview: queued Apply leaves all originals and the unrelated occupant intact");

  // Separate the two failure receipts with a real successful batch. Its dated
  // names are based on individual source mtimes rather than the current time.
  const std::string datedBeta = "2019-12-31-beta.txt";
  const std::map<std::string, FileContents> datedOriginals{
      {dated, {payload, 77, FileStat(folder / dated).st_mtime}},
      {datedBeta, {"beta bytes", 78, FileStat(folder / datedBeta).st_mtime}}};
  for (const auto &[name, contents] : datedOriginals)
    WriteFixture(folder / name, contents);
  batch = openBatch("20??-*.txt", 2);
  rows = Control<BColumnListView>(*batch, "rename preview");
  Control<BTextControl>(*batch, "Prefix:")->SetText("{mtime}-");
  EnableDate(*batch);
  Click(*batch, "Update preview");
  const std::map<std::string, std::string> datedTargets{
      {dated, "2004-02-29-2004-02-29-alpha.txt"},
      {datedBeta, "2019-12-31-2019-12-31-beta.txt"}};
  Wait(*batch, "dated batch ready", [&] {
    for (const auto &[name, proposed] : datedTargets)
      if (!rowMatches(name.c_str(), proposed.c_str(), "Valid name"))
        return false;
    return Control<BButton>(*batch, "apply-rename")->IsEnabled();
  });
  closeBatch(*batch, "Apply rename");
  waitForResult("Bulk rename: 2 completed, 0 skipped, 0 errors");
  for (const auto &[name, proposed] : datedTargets) {
    VerifyFile(folder / proposed, datedOriginals.at(name));
    assert(!fs::exists(folder / name));
  }
  const auto stableDate = folder / "mtime-a-control.txt", changedDate = folder / "mtime-z-change.txt";
  const FileContents stable{"unchanged control bytes", 80, datedOriginals.at(datedBeta).modified};
  FileContents changed{"same source bytes", 79, datedOriginals.at(dated).modified};
  WriteFixture(stableDate, stable);
  WriteFixture(changedDate, changed);
  batch = openBatch("mtime-*.txt", 2);
  rows = Control<BColumnListView>(*batch, "rename preview");
  Control<BTextControl>(*batch, "Prefix:")->SetText("{mtime}-");
  EnableDate(*batch);
  Click(*batch, "Update preview");
  const char *stableTarget = "2019-12-31-mtime-a-control.txt";
  const char *oldDateTarget = "2004-02-29-mtime-z-change.txt";
  Wait(*batch, "mtime-change batch ready", [&] {
    return rows->CountRows() == 2 &&
           rowMatches("mtime-a-control.txt", stableTarget, "Valid name") &&
           rowMatches("mtime-z-change.txt", oldDateTarget, "Valid name") &&
           Control<BButton>(*batch, "apply-rename")->IsEnabled();
  });
  SetDate(changedDate, 2006, 4, 17);
  changed.modified = FileStat(changedDate).st_mtime;
  closeBatch(*batch, "Apply rename");
  waitForResult("Bulk rename: 0 completed, 0 skipped, 1 errors");
  const auto staleSourceError = "A selected entry changed after preview: " + changedDate.string();
  auto history = dynamic_cast<BTextView *>(browser->FindView("history"));
  assert(history && strstr(history->Text(), staleSourceError.c_str()));
  VerifyFile(stableDate, stable);
  VerifyFile(changedDate, changed);
  assert(!fs::exists(folder / stableTarget) && !fs::exists(folder / oldDateTarget) &&
         !fs::exists(folder / "2006-04-17-mtime-z-change.txt"));
  puts("PASS one modification date changed after bulk preview: both originals preserved, neither renamed");

  // A failed batch must not replace the last successful Undo.
  undo(2);
  for (const auto &[name, proposed] : datedTargets) {
    VerifyFile(folder / name, datedOriginals.at(name));
    assert(!fs::exists(folder / proposed));
  }
  puts("PASS dated preview applies and undoes both per-file dates; bytes, BFS attributes and mtimes retained");

  graphPrefix("stale-");
  const auto stale = folder / "graph-c";
  const auto displaced = folder / "external-original";
  fs::rename(stale, displaced);
  const FileContents replacement{"replacement", 88, 1000600000};
  WriteFixture(stale, replacement);
  closeBatch(*batch, "Apply rename");
  waitForResult("Bulk rename: 0 completed", true);
  VerifyFile(displaced, originals.at("graph-c"));
  for (const auto &[name, contents] : originals) {
    VerifyFile(folder / name, name == "graph-c" ? replacement : contents);
    assert(!fs::exists(folder / ("stale-" + name)));
  }
  VerifyFile(late, occupant);
  puts("PASS source replaced after preview: queued Apply leaves the replacement, displaced original, and other rows intact");
  browser->Quit();
  fs::remove_all(folder);
}
