// SPDX-License-Identifier: MIT
#include "Common.h"
#include "PhotoFixture.h"
#include "MainWindow.h"
#include "PanelTools.h"
#include "Pane.h"
#include <Application.h>
#include <Button.h>
#include <CheckBox.h>
#include <Clipboard.h>
#include <ColumnTypes.h>
#include <MenuBar.h>
#include <MenuItem.h>
#include <Node.h>
#include <fs_attr.h>
#include <StringView.h>
#include <TextControl.h>
#include <Window.h>
#include <cassert>
#include <ctime>
#include <filesystem>
#include <fs_attr.h>
#include <fstream>
#include <iterator>
#include <sys/stat.h>
#include <utime.h>

namespace fs = std::filesystem;
namespace {
time_t LocalNoon(int year, int month, int day) {
  struct tm local {};
  local.tm_year = year - 1900;
  local.tm_mon = month - 1;
  local.tm_mday = day;
  local.tm_hour = 12;
  local.tm_isdst = -1;
  const auto value = mktime(&local);
  assert(value != -1);
  return value;
}
void SetDate(const fs::path &file, time_t value) {
  utimbuf times{value, value};
  assert(utime(file.c_str(), &times) == 0);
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
  for (const char *key : {"question", "operation attention text", "history", "status"})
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
  const FileContents alpha{payload, 11, LocalNoon(2004, 2, 29)};
  const FileContents beta{"beta bytes", 22, LocalNoon(2019, 12, 31)};
  WriteFixture(first, alpha);
  WriteFixture(second, beta);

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
    auto item = Control<BMenuBar>(*browser, "menu")->FindItem(kUndoFileAction);
    assert(item);
    Wait(*browser, "Files > Undo file action enabled", [&] {
      browser->MenusBeginning();
      return item->IsEnabled();
    });
    assert(static_cast<BInvoker *>(item)->Invoke() == B_OK);
    const auto expected = "Undo bulk rename: " + std::to_string(changed) +
                          " completed, 0 skipped, 0 errors";
    waitForResult(expected.c_str());
    browser->MenusBeginning();
    auto redo = Control<BMenuBar>(*browser, "menu")->FindItem(kRedoFileAction);
    assert(redo && redo->IsEnabled()); // Earlier ordinary jobs may still be undoable.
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
  VerifyFile(first, alpha);
  VerifyFile(second, beta);
  assert(!fs::exists(folder / "2004-02-29-alpha.txt") && !fs::exists(folder / "2019-12-31-beta.txt"));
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
  // Inline validation reports to the owner window, before a job is enqueued.
  // The history detail view only displays the currently selected receipt.
  auto waitForRefusal = [&](const char *reason) {
    Wait(*browser, reason, [&] {
      auto *notice = dynamic_cast<BTextView *>(browser->FindView("operation attention text"));
      return notice && !notice->IsHidden() && strstr(notice->Text(), reason);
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
  const auto changedTime = LocalNoon(2004, 3, 1);
  SetDate(first, changedTime);
  Click(*browser, "Rename");
  waitForRefusal("File modification date changed. Refresh and preview the name again.");
  VerifyFile(first, {alpha.bytes, alpha.attribute, changedTime});
  assert(!fs::exists(folder / dated) && !fs::exists(folder / "2004-03-01-alpha.txt"));
  SetDate(first, alpha.modified);
  puts("PASS modification date changed after preview: no stale name submitted");

  auto confirm = [&](const char *name, const char *expected, const FileContents &contents) {
    prepare(name, expected);
    Click(*browser, "Rename");
    Wait(*browser, "confirmed name on disk", [&] { return fs::exists(folder / expected); });
    assert(!fs::exists(folder / name));
    VerifyFile(folder / expected, contents);
    printf("PASS confirmed %s -> %s; exact source bytes retained\n", name, expected);
  };
  confirm("alpha.txt", dated, alpha);
  auto historyItem = [&](uint32 command) {
    auto item = Control<BMenuBar>(*browser, "menu")->FindItem(command);
    assert(item);
    Wait(*browser, "file history menu available", [&] {
      browser->MenusBeginning();
      return item->IsEnabled();
    });
    return item;
  };
  auto historyKey = [&](bool redo) {
    auto target = browser->CurrentFocus();
    BMessage key(B_KEY_DOWN);
    key.AddString("bytes", "z");
    key.AddInt32("raw_char", 'z');
    key.AddInt32("modifiers", B_COMMAND_KEY | (redo ? B_SHIFT_KEY : 0));
    assert(target && browser->PostMessage(&key, target) == B_OK);
  };
  // Exercise the same shortcut with a native text control holding its own
  // undoable edit. Neither direction may consume the available file action.
  historyItem(kUndoFileAction);
  auto filter = dynamic_cast<BTextControl *>(pane.FindView("filter"));
  assert(filter);
  auto text = filter->TextView();
  text->MakeFocus();
  assert(text->IsFocus() && !text->TextLength());
  const bool hadUndo = text->DoesUndo();
  text->SetDoesUndo(true);
  BClipboard clip("Listi-file-history-test");
  assert(clip.Lock());
  clip.Clear();
  assert(clip.Data()->AddData("text/plain", B_MIME_TYPE, "a", 1) == B_OK);
  assert(clip.Commit() == B_OK);
  clip.Unlock();
  text->Paste(&clip);
  assert(!strcmp(text->Text(), "a"));
  historyKey(false);
  Wait(*browser, "text undo", [&] { return !text->TextLength(); });
  historyKey(true);
  Wait(*browser, "text redo", [&] { return !strcmp(text->Text(), "a"); });
  text->SetDoesUndo(hadUndo);
  filter->SetText("");
  VerifyFile(folder / dated, alpha);
  assert(!fs::exists(first));

  pane.FocusList();
  auto undoItem = historyItem(kUndoFileAction);
  assert(static_cast<BInvoker *>(undoItem)->Invoke() == B_OK);
  // BFS can expose a restored name before the history job has finished copying
  // the bytes and attributes. Use the user's completion receipt as the fence.
  waitForResult("Undo rename: 1 completed, 0 skipped, 0 errors");
  Wait(*browser, "Files > Undo file action restores the old name", [&] {
    return fs::exists(first) && !fs::exists(folder / dated);
  });
  VerifyFile(first, alpha);
  historyItem(kRedoFileAction);
  pane.FocusList();
  historyKey(true);
  waitForResult("Redo rename: 1 completed, 0 skipped, 0 errors");
  Wait(*browser, "Shift+Command+Z restores the new name", [&] {
    return !fs::exists(first) && fs::exists(folder / dated);
  });
  VerifyFile(folder / dated, alpha);
  puts("PASS ordinary rename through Files > Undo and keyboard Redo; text shortcuts leave files untouched");
  confirm("beta.txt", "2019-12-31-beta.txt", beta);
  std::string metadata(PhotoFixture::exif, sizeof(PhotoFixture::exif) - 1);
  const auto photo = folder / "camera.JPG", target = folder / "2026-01-02-camera.JPG";
  const auto jpeg = PhotoFixture::Jpeg(metadata);
  const auto photoTime = LocalNoon(1998, 7, 3);
  auto photoContents = [&](const std::string &bytes) { return FileContents{bytes, 33, photoTime}; };
  auto save = [&](const std::string &bytes) { WriteFixture(photo, photoContents(bytes)); };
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
  waitForRefusal("EXIF capture date changed or unavailable. Preview the name again.");
  VerifyFile(photo, photoContents(PhotoFixture::Jpeg(invalid)));
  assert(!fs::exists(target) && !fs::exists(folder / "1998-07-03-camera.JPG"));
  save(jpeg);
  previewPhoto("New name: 2026-01-02-camera.JPG");
  Click(*browser, "Rename");
  Wait(*browser, "renamed JPEG", [&] { return fs::exists(target); });
  assert(!fs::exists(photo));
  VerifyFile(target, photoContents(jpeg));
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
    SetDate(folder / name, photoTime);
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
    Wait(*batch, "selected source in row editor", [&] {
      // In a swap the previous row already proposes this source's name.
      // Use rules becomes disabled only once this unedited row is bound.
      return rows->CurrentSelection() == selected && field->IsEnabled() &&
             !strcmp(field->Text(), source) &&
             !Control<BButton>(*batch, "reset-row-name")->IsEnabled();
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
  const auto changedDate = folder / "mtime-change.txt";
  FileContents changed{"same source bytes", 79, LocalNoon(2001, 9, 17)};
  WriteFixture(changedDate, changed);
  const auto peer = folder / "mtime-peer.txt";
  const FileContents peerContents{"unchanged peer", 80, LocalNoon(2002, 5, 1)};
  WriteFixture(peer, peerContents);
  batch = openBatch("mtime-*.txt", 2);
  rows = Control<BColumnListView>(*batch, "rename preview");
  Control<BTextControl>(*batch, "Prefix:")->SetText("{mtime}-");
  EnableDate(*batch);
  Click(*batch, "Update preview");
  const char *oldDateTarget = "2001-09-17-mtime-change.txt";
  Wait(*batch, "mtime-change batch ready", [&] {
    return rows->CountRows() == 2 && rowMatches("mtime-change.txt", oldDateTarget, "Valid name") &&
           rowMatches("mtime-peer.txt", "2002-05-01-mtime-peer.txt", "Valid name") &&
           Control<BButton>(*batch, "apply-rename")->IsEnabled();
  });
  changed.modified = LocalNoon(2006, 4, 17);
  SetDate(changedDate, changed.modified);
  closeBatch(*batch, "Apply rename");
  waitForResult("Bulk rename: 0 completed", true);
  VerifyFile(changedDate, changed);
  VerifyFile(peer, peerContents);
  assert(!fs::exists(folder / "2002-05-01-mtime-peer.txt"));
  assert(!fs::exists(folder / oldDateTarget) && !fs::exists(folder / "2006-04-17-mtime-change.txt"));
  puts("PASS modification date changed after bulk preview: no stale name was applied");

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
  const auto originalNode = FileStat(stale);
  fs::rename(stale, displaced);
  const FileContents replacement{"replacement", 88, 1000600000};
  WriteFixture(stale, replacement);
  const auto replacementNode = FileStat(stale);
  closeBatch(*batch, "Apply rename");
  waitForResult("Bulk rename: 0 completed", true);
  const auto displacedNode = FileStat(displaced), retainedNode = FileStat(stale);
  assert(displacedNode.st_dev == originalNode.st_dev && displacedNode.st_ino == originalNode.st_ino);
  assert(retainedNode.st_dev == replacementNode.st_dev && retainedNode.st_ino == replacementNode.st_ino);
  VerifyFile(displaced, originals.at("graph-c"));
  for (const auto &[name, contents] : originals) {
    VerifyFile(folder / name, name == "graph-c" ? replacement : contents);
    assert(!fs::exists(folder / ("stale-" + name)));
  }
  VerifyFile(late, occupant);
  puts("PASS source replaced after preview: queued Apply leaves the replacement, displaced original, and other rows intact");
  // Open the latest refusal using the same notice a user sees. History
  // displays the selected job, not a running log of every notification.
  auto *details = Control<BButton>(*browser, "open operation details");
  assert(details->IsEnabled() && details->Invoke() == B_OK);
  Wait(*browser, "selected failed bulk job receipt", [&] {
    auto *history = dynamic_cast<BTextView *>(browser->FindView("history"));
    return history && !history->IsHidden() &&
           strstr(history->Text(), "Bulk rename: 0 completed, 0 skipped, 1 errors") &&
           strstr(history->Text(), "The selected entry changed or is unavailable.");
  });
  puts("PASS opened job receipt identifies the failed bulk rename and its source-identity refusal");
  browser->Quit();
  fs::remove_all(folder);
}
