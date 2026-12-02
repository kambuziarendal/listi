// SPDX-License-Identifier: MIT
#include "ApplicationServices.h"
#include "FolderPlayer.h"
#include "FolderMedia.h"
#include "MusicRecognitionStore.h"
#include "PlaybackPolicy.h"
#include <cstring>
#include "PaneModel.h"
#include <Application.h>
#include <Autolock.h>
#include <Button.h>
#include <LayoutBuilder.h>
#include <Slider.h>
#include <Window.h>
#include <cassert>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <cstdlib>
#include <sys/stat.h>
#include <unistd.h>

namespace fs = std::filesystem;

static void Press(BWindow* window, const char* name) {
  BAutolock lock(window);
  auto* button = dynamic_cast<BButton*>(window->FindView(name));
  assert(button && button->IsEnabled() && button->Invoke() == B_OK);
}

static std::string Label(BWindow* window) {
  BAutolock lock(window);
  return dynamic_cast<BButton*>(window->FindView("Play"))->Label();
}

static int Position(BWindow* window) {
  BAutolock lock(window);
  return dynamic_cast<BSlider*>(window->FindView("position"))->Value();
}

static float Offset(BWindow* window) {
  BAutolock lock(window);
  return window->FindView("track")->Bounds().left;
}

template<class F> static void Wait(F condition) {
  for (int i = 0; i < 100 && !condition(); ++i) snooze(50000);
  assert(condition());
}

static BWindow* Floating() {
  for (int i = 0; BWindow* w = be_app->WindowAt(i); ++i)
    if (std::string(w->Title()) == "Folder player") return w;
  return nullptr;
}

static std::string Bytes(const fs::path& path) {
  std::ifstream file(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

// Real Media Kit frames: one synthetic clip has AAC audio, its twin has no audio track.
static void CheckVideo(const char* file) {
  struct stat st{};
  assert(lstat(file, &st) == 0);
  Listi::SpokenPart part;
  part.path = file;
  part.stamp = Listi::MusicFileStamp(st);
  Listi::FolderMedia media(part, 0, false);
  assert(media.HasVideo() && media.Picture());
  auto first = media.Picture();
  Wait([&] {
    media.UpdatePicture();
    return media.PositionMs() > 300 && std::memcmp(first->Bits(), media.Picture()->Bits(),
                                                   first->BitsLength()) != 0;
  });
  media.Pause(true);
  snooze(100000);
  auto position = media.PositionMs();
  snooze(120000);
  assert(media.PositionMs() == position);
  Listi::FolderMedia sought(part, 2100, true);
  sought.UpdatePicture();
  assert(sought.Picture() && std::abs(sought.PositionMs()-2100) < 110);
  sought.Pause(false);
  Wait([&] { sought.UpdatePicture(); return sought.Ended(); });
}

int main() {
  BApplication app("application/x-vnd.Listi-folder-play-test");
  CheckVideo("tests/folder-motion.mp4");
  CheckVideo("tests/folder-silent.mp4");
  char tmp[] = "/tmp/listi-player-XXXXXX";
  assert(mkdtemp(tmp));
  fs::path folder(tmp);
  fs::create_directory(folder/"sub");
  const fs::path fixture = "tests/spoken-playback-vorbis.ogg";
  const auto bookmark = fs::path(SettingsPath("Listi_listening.sqlite3").String());
  const bool existed = fs::exists(bookmark);
  const auto before = Bytes(bookmark);
  PaneEntry rows[4];
  std::vector<PaneEntry*> visible;
  // Neither alphabetical nor directory order; a nested row must never play.
  const fs::path names[] = {"z.ogg", std::string(170, 'a')+".ogg", "sub/nested.ogg", "b.ogg"};
  for (int i = 0; i < 4; ++i) {
    auto path = folder/names[i];
    fs::copy_file(fixture, path);
    struct stat st{};
    assert(lstat(path.c_str(), &st) == 0);
    rows[i].path = path.string();
    rows[i].name = path.filename().string();
    rows[i].device = st.st_dev;
    rows[i].node = st.st_ino;
    visible.push_back(&rows[i]);
  }
  auto* window = new BWindow(BRect(20,20,740,100), "Test dock", B_TITLED_WINDOW,
                             B_AUTO_UPDATE_SIZE_LIMITS);
  auto* dock = Listi::CreateFolderPlayer();
  BLayoutBuilder::Group<>(window, B_HORIZONTAL).Add(dock);
  Listi::PlayFolder(dock, tmp, visible, rows[1].path);
  window->Show();
  Wait([&]{ return Position(window) > 0 && Offset(window) > 0; });
  Press(window, "Play"); // Currently labelled Pause.
  Wait([&]{ return Label(window) == "Play"; });
  {
    BAutolock lock(window);
    auto* slider = dynamic_cast<BSlider*>(window->FindView("position"));
    slider->SetValue(850);
    assert(slider->Invoke() == B_OK);
  }
  snooze(500000);
  Press(window, "Detach");
  Wait([]{ return Floating() != nullptr; });
  auto* floating = Floating();
  Wait([&]{ return Position(floating) >= 845 && Label(floating) == "Play"; });
  Press(floating, "Play");
  Wait([&]{ return Position(floating) > 860; });
  Press(floating, "Attach");
  Wait([&]{ return !Floating() && Position(window) > 860; });
  Wait([&]{ return Position(window) < 100 && Offset(window) == 0; }); // EOF -> b.ogg
  {
    BAutolock lock(window);
    assert(!dynamic_cast<BButton*>(window->FindView("Next"))->IsEnabled());
  }
  Press(window, "Previous");
  Wait([&]{ return Offset(window) > 0; });
  Press(window, "Previous");
  Wait([&]{ return Offset(window) == 0; });
  Press(window, "Next");
  Wait([&]{ return Offset(window) > 0; });
  Press(window, "Detach");
  Wait([]{ return Floating() != nullptr; });
  Listi::embeddedPlaybackEnabled = false;
  Wait([]{ return Floating() == nullptr; });
  Wait([&]{ BAutolock lock(window); return dock->IsHidden(dock); });
  {
    BAutolock lock(window);
    Listi::PlayFolder(dock, tmp, visible, rows[0].path);
    assert(dock->IsHidden(dock));
    Listi::embeddedPlaybackEnabled = true;
    Listi::PlayFolder(dock, tmp, visible, rows[0].path);
    assert(!dock->IsHidden(dock));
  }
  Press(window, "Close");
  Wait([&]{ BAutolock lock(window); return dock->IsHidden(dock); });
  // Exercise the same dock, picture button and floating controls for silent video.
  const auto videoPath = folder/"silent.mp4";
  fs::copy_file("tests/folder-silent.mp4", videoPath);
  struct stat st{};
  assert(lstat(videoPath.c_str(), &st) == 0);
  PaneEntry videoRow;
  videoRow.name = "silent.mp4";
  videoRow.path = videoPath.string();
  videoRow.device = st.st_dev;
  videoRow.node = st.st_ino;
  {
    BAutolock lock(window);
    Listi::PlayFolder(dock, tmp, {&videoRow}, videoRow.path);
  }
  Press(window, "Play");
  Wait([&]{ return Label(window) == "Play"; });
  Press(window, "Picture");
  Wait([&]{
    BAutolock lock(window);
    auto* image = window->FindView("video picture");
    return image->IsHidden(image);
  });
  Press(window, "Detach");
  Wait([]{ return Floating() != nullptr; });
  Press(Floating(), "Picture");
  Wait([]{
    auto* w = Floating();
    BAutolock lock(w);
    return !w->FindView("video picture")->IsHidden();
  });
  Press(Floating(), "Play");
  Wait([]{ return Position(Floating()) > 20; });
  Listi::embeddedPlaybackEnabled = false;
  Wait([]{ return Floating() == nullptr; });
  Listi::embeddedPlaybackEnabled = true;
  for (auto& row : rows) assert(Bytes(row.path) == Bytes(fixture));
  assert(fs::exists(bookmark) == existed && Bytes(bookmark) == before);
  assert(window->Lock());
  window->Quit();
  fs::remove_all(folder);
}
