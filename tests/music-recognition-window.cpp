// SPDX-License-Identifier: MIT
#include "MusicLookupProcess.h"
#include "MusicRecognitionWindow.h"
#include "MusicRecognitionStore.h"
#include <Application.h>
#include <Button.h>
#include <ListView.h>
#include <String.h>
#include <TextControl.h>
#include <Window.h>
#include <cassert>
#include <filesystem>
#include <fstream>
#include <unistd.h>

namespace fs = std::filesystem;
static fs::path root;
static std::string file;
extern "C" BString __wrap__Z12SettingsPathPKc(const char* name) {
  return (root / name).c_str();
}
extern "C" Listi::MusicLookupReply __wrap__ZN5Listi14RunMusicLookupERKSsS1_S1_RKSt6atomicIbE(
    const std::string&, const std::string&, const std::string&, const std::atomic<bool>&) {
  return {"{\"status\":\"ok\",\"tracks\":[{\"path\":\"" + file +
      "\",\"matches\":[{\"recording_id\":\"a\",\"title\":\"First\"},"
      "{\"recording_id\":\"b\",\"title\":\"Second\"}]}],\"releases\":[]}", true};
}

template<class F> static void Wait(const char* step, F check) {
  const auto until = system_time() + 5000000;
  while (!check()) {
    if (system_time() >= until) {
      fprintf(stderr, "FAIL timeout: %s\n", step);
      _exit(1);
    }
    snooze(10000);
  }
}

int main() {
  BApplication app("application/x-vnd.Listi-recognition-window-test");
  char scratch[] = "/tmp/listi-music-window-XXXXXX";
  assert(mkdtemp(scratch));
  root = fs::canonical(scratch);
  file = root / "track.mp3";
  std::ofstream(file) << "synthetic media";
  Listi::OpenMusicRecognitionWindow(BMessenger(), {file});
  BWindow* window = app.WindowAt(0);
  assert(window && window->Lock());
  const BMessenger dialog(window);
  auto* client = dynamic_cast<BTextControl*>(window->FindView("client key"));
  auto* lookup = dynamic_cast<BButton*>(window->FindView("recognize"));
  auto* tracks = dynamic_cast<BListView*>(window->FindView("track list"));
  auto* recordings = dynamic_cast<BListView*>(window->FindView("recording list"));
  auto* apply = dynamic_cast<BButton*>(window->FindView("apply"));
  assert(client && lookup && tracks && recordings && apply);
  client->SetText("fixture");
  assert(lookup->Invoke() == B_OK);
  window->Unlock();
  Wait("recording choices", [&] {
    assert(window->Lock());
    const bool ready = recordings->CountItems() == 3;
    if (ready) {
      assert(!apply->IsEnabled());
      // The initial track selection notification can still be queued when a
      // user chooses their recording. Deliver it before the recording event.
      assert(window->PostMessage(tracks->SelectionMessage()) == B_OK);
      recordings->Select(2);
    }
    window->Unlock();
    return ready;
  });
  Wait("Use selection enabled", [&] {
    assert(window->Lock());
    const bool ready = apply->IsEnabled();
    if (ready) assert(apply->Invoke() == B_OK);
    window->Unlock();
    return ready;
  });
  Wait("chosen title read back", [&] {
    struct stat state;
    assert(lstat(file.c_str(), &state) == 0);
    return Listi::RecognizedMusicTags(file, state).title == "Second";
  });
  Wait("dialog closed", [&] { return !dialog.IsValid(); });
  fs::remove_all(root);
  puts("PASS chosen individual recording survives queued track selection and is applied");
}
