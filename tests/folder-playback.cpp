// SPDX-License-Identifier: MIT
#include "ApplicationServices.h"
#include "FolderPlayer.h"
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

int main() {
  BApplication app("application/x-vnd.Listi-folder-play-test");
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
  Press(window, "Close");
  Wait([&]{ BAutolock lock(window); return dock->IsHidden(dock); });
  for (auto& row : rows) assert(Bytes(row.path) == Bytes(fixture));
  assert(fs::exists(bookmark) == existed && Bytes(bookmark) == before);
  assert(window->Lock());
  window->Quit();
  fs::remove_all(folder);
}
