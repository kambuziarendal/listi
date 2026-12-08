// SPDX-License-Identifier: MIT
#include "MusicLookupProcess.h"
#include "MusicRecognitionWindow.h"
#include <Application.h>
#include <Autolock.h>
#include <Button.h>
#include <CheckBox.h>
#include <File.h>
#include <fs_attr.h>
#include <ListView.h>
#include <String.h>
#include <StringView.h>
#include <TextControl.h>
#include <Window.h>
#include <atomic>
#include <cassert>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <unistd.h>

namespace fs = std::filesystem;
static fs::path root, audio;
static std::atomic<int> lookups{0};
extern "C" BString __wrap__Z12SettingsPathPKc(const char* name) {
  return (root / name).c_str();
}
extern "C" Listi::MusicLookupReply __wrap__ZN5Listi14RunMusicLookupERKSsS1_S1_RKSt6atomicIbE(
    const std::string&, const std::string&, const std::string&, const std::atomic<bool>&) {
  ++lookups;
  return {"{\"status\":\"ok\",\"tracks\":[{\"path\":\"" + audio.string() +
          "\",\"matches\":[{\"recording_id\":\"fixture\",\"artist\":\"Artist\",\"title\":\"Blå\"}]}],\"releases\":[]}", true};
}

template<class F> static void Wait(const char* step, F predicate) {
  const auto until = system_time() + 5000000;
  while (!predicate()) {
    if (system_time() >= until) {
      fprintf(stderr, "FAIL timeout: %s\n", step);
      _exit(1);
    }
    snooze(10000);
  }
}

static BWindow* Window(const char* title) {
  BWindow* found = nullptr;
  Wait(title, [&] {
    for (int32 i = 0; i < be_app->CountWindows(); ++i) {
      auto* window = be_app->WindowAt(i);
      if (window && !strcmp(window->Title(), title)) { found = window; break; }
    }
    return found != nullptr;
  });
  return found;
}

template<class T> static T* Control(BWindow& window, const char* name) {
  auto* result = dynamic_cast<T*>(window.FindView(name));
  assert(result);
  return result;
}

static void Click(BWindow& window, const char* name) {
  BAutolock lock(&window);
  assert(lock.IsLocked());
  auto* button = Control<BButton>(window, name);
  assert(button->IsEnabled() && button->Invoke() == B_OK);
}

static BWindow* Recognize() {
  Listi::OpenMusicRecognitionWindow(BMessenger(), {audio.string()});
  return Window("Listi: Recognize music");
}

static BWindow* Preview(BWindow& recognition) {
  Click(recognition, "accepted attributes");
  return Window("Listi: Write music attributes");
}

static void TickTitle(BWindow& preview) {
  BAutolock lock(&preview);
  assert(lock.IsLocked());
  auto* title = Control<BCheckBox>(preview, "Media:Title");
  auto* artist = Control<BCheckBox>(preview, "Audio:Artist");
  assert(title->IsEnabled() && artist->IsEnabled());
  assert(title->Value() == B_CONTROL_OFF && artist->Value() == B_CONTROL_OFF);
  assert(!Control<BButton>(preview, "write fields")->IsEnabled());
  assert(strstr(Control<BStringView>(preview, "Media:Title current")->Text(), "Original"));
  assert(strstr(Control<BStringView>(preview, "Media:Title accepted")->Text(), "Blå"));
  title->SetValue(B_CONTROL_ON);
  assert(title->Invoke() == B_OK);
}

static void ExpectTitle(const char* value) {
  BFile file(audio.c_str(), B_READ_ONLY);
  attr_info info;
  assert(file.GetAttrInfo("Media:Title", &info) == B_OK && info.type == B_STRING_TYPE);
  assert(info.size == off_t(strlen(value) + 1));
  BString text;
  assert(file.ReadAttrString("Media:Title", &text) == B_OK && text == value);
  assert(file.GetAttrInfo("Audio:Artist", &info) == B_ENTRY_NOT_FOUND);
}

int main() {
  BApplication app("application/x-vnd.Listi-MusicAttrWindowTest");
  char dir[] = "/boot/home/listi-attribute-ui-XXXXXX";
  assert(mkdtemp(dir));
  root = fs::canonical(dir);
  audio = root / "Song.mp3";
  std::ofstream(audio) << "fixture";
  {
    BFile file(audio.c_str(), B_READ_WRITE);
    const BString original("Original");
    assert(file.WriteAttrString("Media:Title", &original) == B_OK);
  }
  auto* recognition = Recognize();
  const BMessenger first(recognition);
  {
    BAutolock lock(recognition);
    auto* entry = dynamic_cast<BButton*>(recognition->FindView("accepted attributes"));
    assert(!entry || !entry->IsEnabled() || entry->IsHidden());
    Control<BTextControl>(*recognition, "client key")->SetText("fixture");
    assert(Control<BButton>(*recognition, "recognize")->Invoke() == B_OK);
  }
  Wait("fixture result", [&] {
    BAutolock lock(recognition);
    auto* list = Control<BListView>(*recognition, "recording list");
    if (list->CountItems() != 2) return false;
    list->Select(1);
    return true;
  });
  Wait("private selection enabled", [&] {
    BAutolock lock(recognition);
    return Control<BButton>(*recognition, "apply")->IsEnabled();
  });
  Click(*recognition, "apply");
  Wait("private choice saved and window closed", [&] { return !first.IsValid(); });
  ExpectTitle("Original");

  recognition = Recognize();
  auto* preview = Preview(*recognition);
  const BMessenger cancel(preview);
  TickTitle(*preview);
  Click(*preview, "cancel write");
  Wait("preview closed", [&] { return !cancel.IsValid(); });
  ExpectTitle("Original");
  preview = Preview(*recognition);
  TickTitle(*preview);
  Wait("explicit write enabled", [&] {
    BAutolock lock(preview);
    return Control<BButton>(*preview, "write fields")->IsEnabled();
  });
  Click(*preview, "write fields");
  Wait("write success", [&] {
    BAutolock lock(preview);
    return !strncmp(Control<BStringView>(*preview, "write status")->Text(), "Wrote ", 6);
  });
  ExpectTitle("Blå");
  assert(lookups == 1);
  std::ifstream input(audio, std::ios::binary);
  assert(std::string(std::istreambuf_iterator<char>(input), {}) == "fixture");
  const BMessenger finished(preview), remaining(recognition);
  Click(*preview, "cancel write");
  Click(*recognition, "cancel");
  Wait("all dialogs closed", [&] { return !finished.IsValid() && !remaining.IsValid(); });
  fs::remove_all(root);
  puts("PASS explicit private Use selection, offline reopen, unchecked preview, Cancel, selective BFS write, independent readback");
}
