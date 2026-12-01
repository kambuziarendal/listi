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
#include <StringView.h>
#include <TextControl.h>
#include <Window.h>
#include <cassert>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iterator>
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
  Click(*batch, "Close");
  batch->Unlock();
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
  Click(*batch, "Close");
  batch->Unlock();
  assert(!fs::exists(folder / "cam-first-2026-01-02.JPG") && Read(occupied) == "not selected");
  for (const auto &[name, bytes] : images) assert(Read(folder / name) == bytes);
  puts("PASS Files > Bulk rename: four rows, common mtime 1998-07-03, capture suffixes 2026-01-02 and 2000-02-29; missing and invalid rows blocked, refreshed collision distinguished, originals and occupant unchanged");
  browser->Quit();
  fs::remove_all(folder);
}
