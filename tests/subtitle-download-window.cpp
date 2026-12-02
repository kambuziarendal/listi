// SPDX-License-Identifier: MIT
#include "Common.h"
#include "MainWindow.h"
#include "Pane.h"
#include "PanelTools.h"
#include "PlainUtf8.h"
#include "SavedSearches.h"
#include "SubtitleDownload.h"
#include "SubtitleDownloadWindow.h"
#include <Application.h>
#include <Autolock.h>
#include <Button.h>
#include <ListView.h>
#include <MenuBar.h>
#include <MenuField.h>
#include <MenuItem.h>
#include <StringItem.h>
#include <TextControl.h>
#include <TextView.h>
#include <Window.h>
#include <atomic>
#include <cassert>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sys/stat.h>

namespace fs = std::filesystem;
namespace {
const char *publicTitle = "Sintel movie 4K.webm";
const char *vtt = "WEBVTT\n\n00:00:01.000 --> 00:00:02.000\nHello.\n\n";
std::atomic<int> finds{0}, commonsFetches{0}, archiveFinds{0}, archiveGets{0};
std::atomic<int> archiveSearches{0};
const std::string archiveVtt = "WEBVTT\n\nNOTE Internet Archive\nCredited creator: Open Movie crew\n"
    "Item rights link: https://creativecommons.org/licenses/by/3.0/\nItem rights: " +
    std::string(166, 'a') + "🎞. Full declaration.\nSubtitle creator: Example translator\n"
    "Subtitle rights link: https://creativecommons.org/licenses/by/4.0/\nSubtitle rights: Track-specific terms\n\n00:00:01.000 --> 00:00:02.000\nHola.\n";
std::atomic<bool> holdNext{false};
sem_id fetching, resumeFetch, finished;

template<class F> void Wait(const char *reason, F ready) {
  const bigtime_t until = system_time() + 8000000;
  do {
    if (ready()) return;
    snooze(20000);
  } while (system_time() < until);
  throw std::runtime_error(reason);
}
template<class T> T& Control(BWindow &window, const char *name) {
  auto *view = dynamic_cast<T *>(window.FindView(name));
  assert(view);
  return *view;
}
void Click(BWindow &window, const char *name) {
  BAutolock lock(&window);
  auto &button = Control<BButton>(window, name);
  assert(!button.IsHidden() && button.IsEnabled() && button.Invoke() == B_OK);
}
std::string Bytes(const fs::path &path) {
  std::ifstream file(path, std::ios::binary);
  assert(file);
  return {std::istreambuf_iterator<char>(file), {}};
}
struct Fixture {
  fs::path root;
  Fixture() {
    char tmp[] = "/boot/home/subtitle-ui-XXXXXX";
    assert(mkdtemp(tmp));
    root = fs::canonical(tmp);
  }
  ~Fixture() { std::error_code error; fs::remove_all(root, error); }
};

BWindow *Open(BWindow &browser, Pane &pane, const fs::path &selected) {
  Wait("open real Files menu from refreshed local pane", [&] {
    BAutolock lock(&browser);
    if (pane.IsScanning() || !pane.LocationValid() || selected.parent_path() != pane.Path()) return false;
    pane.FocusList();
    if (pane.MatchPattern(selected.filename().c_str(), true) != 1 || pane.SelectedPath() != selected.string())
      return false;
    browser.MenusBeginning();
    auto &menu = Control<BMenuBar>(browser, "menu");
    auto *item = menu.FindItem(Listi::kDownloadSubtitles);
    return item && item->IsEnabled() && std::string(item->Label()) == "Download subtitles…" &&
           static_cast<BInvoker *>(item)->Invoke() == B_OK;
  });
  BWindow *dialog = nullptr;
  Wait("subtitle download window", [&] {
    for (int32 i = 0; i < be_app->CountWindows(); ++i) {
      auto *w = be_app->WindowAt(i);
      if (!w) continue;
      BAutolock lock(w);
      if (lock.IsLocked() && std::string(w->Title()) == "Download subtitles") dialog = w;
    }
    return dialog != nullptr;
  });
  return dialog;
}
void Close(BWindow &dialog) {
  BMessenger target(&dialog);
  Click(dialog, "subtitle close");
  Wait("close without waiting on provider", [&] { return !target.IsValid(); });
}
void Enter(BWindow &dialog, const char *title, const char *lang) {
  Wait("local video verified before data entry", [&] {
    BAutolock lock(&dialog);
    auto &field = Control<BTextControl>(dialog, "subtitle title");
    if (!field.IsEnabled()) return false;
    field.SetText(title);
    Control<BTextControl>(dialog, "subtitle language").SetText(lang);
    return true;
  });
  Wait("new input accepted", [&] {
    BAutolock lock(&dialog); return Control<BButton>(dialog, "subtitle find").IsEnabled();
  });
}
void ReadyToSave(BWindow &dialog) {
  Wait("download in memory awaiting explicit confirmation", [&] {
    BAutolock lock(&dialog); return Control<BButton>(dialog, "subtitle save").IsEnabled();
  });
}
void StatusContains(BWindow &dialog, const std::string &expected) {
  Wait(expected.c_str(), [&] {
    BAutolock lock(&dialog);
    return std::string(Control<BTextView>(dialog, "subtitle status").Text()).find(expected) != std::string::npos;
  });
}
}

// The provider is the only fake: real menu dispatch, media-track probe,
// asynchronous work, caption validation, exclusive writing and read-back.
extern "C" std::vector<std::string> __wrap__ZN5Listi17FindCommonsTitlesERKSsS1_(
    const std::string &prefix, const std::string &language) {
  assert(prefix == "Sintel" && language == "en");
  ++finds;
  return {publicTitle};
}
extern "C" std::string __wrap__ZN5Listi15FetchCommonsVttERKSsS1_(
    const std::string &title, const std::string &language) {
  assert(title == publicTitle && (language == "en" || language == "nb"));
  ++commonsFetches;
  if (holdNext.exchange(false)) {
    release_sem(fetching);
    assert(acquire_sem_etc(resumeFetch, 1, B_RELATIVE_TIMEOUT, 8000000) == B_OK);
    release_sem(finished);
  }
  return vtt;
}

extern "C" std::vector<Listi::ArchiveSubtitleItem> __wrap__ZN5Listi18SearchArchiveItemsERKSsS1_(
    const std::string &query, const std::string &language) {
  assert(query == "Sintel" && language == "es");
  ++archiveSearches;
  std::vector<Listi::ArchiveSubtitleItem> items{{"sintel_original", "Sintel"}};
  for (int edition = 2; edition < 30; ++edition)
    items.push_back({"sintel_" + std::to_string(edition), "Sintel"});
  items.push_back({"sintel_esp", "Sintel"});
  return items;
}
extern "C" std::vector<std::string> __wrap__ZN5Listi20FindArchiveSubtitlesERKSsS1_(
    const std::string &item, const std::string &language) {
  assert((item == "sintel_direct" || item == "sintel_esp") && language == "es");
  ++archiveFinds;
  if (item == "sintel_direct") return {"direct.es.srt"};
  std::vector<std::string> tracks;
  for (int version = 1; version < 14; ++version)
    tracks.push_back("version" + std::to_string(version) + ".es.vtt");
  tracks.push_back("alternate.es.vtt");
  return tracks;
}
extern "C" std::string __wrap__ZN5Listi15FetchArchiveVttERKSsS1_S1_(
    const std::string &item, const std::string &track, const std::string &language) {
  ++archiveGets;
  if (item == "sintel_direct" && track == "direct.es.srt" && language == "es")
    return "WEBVTT\n\nNOTE Internet Archive\nNo rights information supplied by the item.\n"
           "\n00:00:01.000 --> 00:00:02.000\nDirect.\n";
  assert(item == "sintel_esp" && track == "alternate.es.vtt" && language == "es");
  return archiveVtt;
}

int main() {
  BApplication app("application/x-vnd.Listi-CommonsSubtitleTest");
  Fixture fixture;
  const auto folder = fixture.root / "videos";
  fs::create_directory(folder);
  const auto movie = folder / "Private project.mp3", other = folder / "not video.mkv";
  fs::copy_file("tests/folder-silent.mp4", movie);
  std::ofstream(other) << "not a movie";
  const auto source = Bytes(movie);
  const auto mtime = fs::last_write_time(movie);
  const auto english = folder / "Private project.en.vtt", norwegian = folder / "Private project.nb.vtt";
  auto *browser = CreateMainWindow(Preferences{}, {}, {}, false, {}, false);
  auto &pane = Control<Listi::PanelTools>(*browser, "first panel tools").Files();
  pane.Navigate(folder.c_str());
  browser->Show();

  Wait("multi-selection cannot download subtitles", [&] {
    BAutolock lock(browser);
    if (pane.IsScanning() || !pane.LocationValid() || folder != pane.Path()) return false;
    pane.FocusList();
    if (pane.MatchPattern("*", true) != 2) return false;
    browser->MenusBeginning();
    auto *menu = Control<BMenuBar>(*browser, "menu").FindItem(Listi::kDownloadSubtitles);
    assert(menu && !menu->IsEnabled());
    return true;
  });
  auto *dialog = Open(*browser, pane, other);
  StatusContains(*dialog, "video track");
  { BAutolock lock(dialog); assert(!Control<BButton>(*dialog, "subtitle fetch").IsEnabled()); }
  Close(*dialog);
  dialog = Open(*browser, pane, movie);
  {
    BAutolock lock(dialog);
    assert(std::string(Control<BTextControl>(*dialog, "subtitle title").Text()).empty());
    assert(std::string(Control<BTextView>(*dialog, "subtitle destination").Text()) ==
           "Save as: " + english.string());
  }
  assert(finds == 0 && commonsFetches == 0 && !fs::exists(english));
  Enter(*dialog, "Sintel", "en");
  Click(*dialog, "subtitle find");
  Wait("public title results", [&] {
    BAutolock lock(dialog);
    auto &choices = Control<BListView>(*dialog, "subtitle matches");
    if (choices.IsHidden() || choices.CountItems() != 1) return false;
    choices.Select(0);
    return true;
  });
  Wait("selection fills public title", [&] {
    BAutolock lock(dialog);
    return Control<BTextControl>(*dialog, "subtitle title").Text() == std::string(publicTitle);
  });
  Click(*dialog, "subtitle fetch");
  ReadyToSave(*dialog);
  assert(finds == 1 && commonsFetches == 1 && !fs::exists(english));
  Click(*dialog, "subtitle save");
  StatusContains(*dialog, "Subtitle saved");
  assert(Bytes(english) == vtt && Bytes(movie) == source && fs::last_write_time(movie) == mtime);
  {
    BAutolock lock(dialog);
    auto *source = Control<BMenuField>(*dialog, "subtitle source").Menu()->FindItem("Internet Archive");
    assert(source && static_cast<BInvoker *>(source)->Invoke() == B_OK);
  }
  Wait("switch source without sharing prior title", [&] {
    BAutolock lock(dialog);
    return std::string(Control<BTextControl>(*dialog, "subtitle title").Text()).empty();
  });
  assert(archiveSearches == 0 && archiveFinds == 0 && archiveGets == 0);
  // Direct public identifiers still work without a search. Editing the field
  // must discard this track list, rather than attach it to the new title.
  Enter(*dialog, "sintel_direct", "es");
  Click(*dialog, "subtitle find");
  StatusContains(*dialog, "Select a subtitle track");
  {
    BAutolock lock(dialog);
    Control<BListView>(*dialog, "subtitle matches").Select(0);
  }
  StatusContains(*dialog, "Track selected");
  Click(*dialog, "subtitle fetch");
  ReadyToSave(*dialog);
  StatusContains(*dialog, "No rights information supplied by the item.");
  Enter(*dialog, "Sintel", "es");
  Wait("new query clears prior tracks without contacting either provider", [&] {
    BAutolock lock(dialog);
    return Control<BListView>(*dialog, "subtitle matches").CountItems() == 0 &&
           !Control<BButton>(*dialog, "subtitle save").IsEnabled() &&
           Control<BButton>(*dialog, "subtitle archive search").IsEnabled();
  });
  assert(archiveSearches == 0 && archiveFinds == 1 && archiveGets == 1);
  Click(*dialog, "subtitle archive search");
  Wait("choose exact Archive item among same-title editions", [&] {
    BAutolock lock(dialog);
    auto &list = Control<BListView>(*dialog, "subtitle matches");
    if (list.IsHidden() || list.CountItems() != 30) return false;
    const auto label = [&](int index) { return std::string(static_cast<BStringItem *>(list.ItemAt(index))->Text()); };
    assert(label(0) == "Sintel [sintel_original]" && label(29) == "Sintel [sintel_esp]");
    assert(list.CurrentSelection() == -1 && !Control<BButton>(*dialog, "subtitle find").IsEnabled() &&
           !Control<BButton>(*dialog, "subtitle fetch").IsEnabled());
    list.Select(29);
    return true;
  });
  StatusContains(*dialog, "Selected: Sintel [sintel_esp]");
  assert(archiveSearches == 1 && archiveFinds == 1 && archiveGets == 1);
  { BAutolock lock(dialog); assert(!Control<BButton>(*dialog, "subtitle fetch").IsEnabled()); }
  Click(*dialog, "subtitle find");
  Wait("explicit Archive track choice", [&] {
    BAutolock lock(dialog);
    auto &list = Control<BListView>(*dialog, "subtitle matches");
    if (list.IsHidden() || list.CountItems() != 14) return false;
    assert(!Control<BButton>(*dialog, "subtitle fetch").IsEnabled());
    list.Select(13);
    return true;
  });
  Wait("selected filename does not replace the public item identifier", [&] {
    BAutolock lock(dialog);
    return Control<BButton>(*dialog, "subtitle fetch").IsEnabled() &&
           std::string(Control<BTextControl>(*dialog, "subtitle title").Text()) == "sintel_esp";
  });
  Click(*dialog, "subtitle fetch");
  ReadyToSave(*dialog);
  const auto spanish = folder / "Private project.es.vtt";
  StatusContains(*dialog, "Credited creator: Open Movie crew");
  StatusContains(*dialog, "Item rights link: https://creativecommons.org/licenses/by/3.0/");
  StatusContains(*dialog, "Subtitle creator: Example translator");
  StatusContains(*dialog, "Subtitle rights link: https://creativecommons.org/licenses/by/4.0/");
  StatusContains(*dialog, "Subtitle rights: Track-specific terms");
  {
    BAutolock lock(dialog);
    const std::string preview = Control<BTextView>(*dialog, "subtitle status").Text();
    assert(Listi::ValidPlainUtf8(preview) && preview.find("Item rights: ") != preview.npos &&
           preview.find("…") != preview.npos && preview.find("Full declaration") == preview.npos);
  }
  assert(!fs::exists(spanish) && archiveSearches == 1 && archiveFinds == 2 && archiveGets == 2);
  Click(*dialog, "subtitle save");
  StatusContains(*dialog, "Subtitle saved");
  assert(Bytes(spanish) == archiveVtt && Bytes(english) == vtt && Bytes(movie) == source);
  Close(*dialog);

  // The same workflow may not overwrite a preexisting file, even on retry.
  std::ofstream(english) << "preserve existing subtitle";
  dialog = Open(*browser, pane, movie);
  Enter(*dialog, publicTitle, "en");
  Click(*dialog, "subtitle fetch");
  ReadyToSave(*dialog);
  Click(*dialog, "subtitle save");
  Wait("existing subtitle refused", [&] {
    BAutolock lock(dialog);
    const std::string status = Control<BTextView>(*dialog, "subtitle status").Text();
    return status.find("Downloaded:") == status.npos && status.find("Subtitle saved") == status.npos;
  });
  assert(Bytes(english) == "preserve existing subtitle");
  Close(*dialog);

  // Closing before the background fetch completes cannot publish a sidecar.
  fetching = create_sem(0, "in provider");
  resumeFetch = create_sem(0, "return VTT");
  finished = create_sem(0, "provider returned");
  assert(fetching >= 0 && resumeFetch >= 0 && finished >= 0);
  dialog = Open(*browser, pane, movie);
  Enter(*dialog, publicTitle, "nb");
  holdNext = true;
  Click(*dialog, "subtitle fetch");
  assert(acquire_sem_etc(fetching, 1, B_RELATIVE_TIMEOUT, 8000000) == B_OK);
  Close(*dialog);
  release_sem(resumeFetch);
  assert(acquire_sem_etc(finished, 1, B_RELATIVE_TIMEOUT, 5000000) == B_OK);

  dialog = Open(*browser, pane, movie);
  Enter(*dialog, publicTitle, "nb");
  Click(*dialog, "subtitle fetch");
  ReadyToSave(*dialog);
  assert(!fs::exists(norwegian));
  auto original = fixture.root / "original.mp3";
  fs::rename(movie, original);
  fs::copy_file(original, movie); // same name and bytes, different node
  Click(*dialog, "subtitle save");
  StatusContains(*dialog, "changed");
  assert(!fs::exists(norwegian) && Bytes(movie) == source && Bytes(original) == source &&
         fs::last_write_time(original) == mtime && Bytes(other) == "not a movie");
  Close(*dialog);
  delete_sem(fetching);
  delete_sem(resumeFetch);
  delete_sem(finished);
  assert(browser->Lock());
  browser->Quit();
  std::cout << "PASS subtitle menu, both providers: no unsolicited requests, Commons prefix and Archive edition/track choices, explicit save, "
               "no overwrite, cancellation and video replacement" << std::endl;
}
