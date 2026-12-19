// SPDX-License-Identifier: MIT
#include "ApplicationServices.h"
#include "FolderPlayer.h"
#include "FolderMedia.h"
#include "VideoFrameTime.h"
#include "MediaFolderKind.h"
#include "Common.h"
#include "MainWindow.h"
#include "Pane.h"
#include "PanelTools.h"
#include "SavedSearches.h"
#include "MusicRecognitionStore.h"
#include "PlaybackPolicy.h"
#include <cstring>
#include "PaneModel.h"
#include <Application.h>
#include <Autolock.h>
#include <Button.h>
#include <ToolTip.h>
#include <LayoutBuilder.h>
#include <MenuBar.h>
#include <MenuItem.h>
#include <Screen.h>
#include <Slider.h>
#include <Window.h>
#include <cassert>
#include <algorithm>
#include <atomic>
#include <iostream>
#include <map>
#include <stdexcept>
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

static std::string TransportTip(BView* view) {
  auto* tip = dynamic_cast<BTextToolTip*>(view->ToolTip());
  assert(tip);
  return tip->Text();
}

static std::string Label(BWindow* window) {
  BAutolock lock(window);
  return TransportTip(window->FindView("Play"));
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

// Stall after real output creation, then observe only that worker until Stop.
static std::atomic<bool> holdOpen{false}, staleLookup{false};
static thread_local bool watchDiscard = false;
static sem_id opened, allowOpen, discarded;
extern "C" void __real__ZN5Listi11FolderMediaC1ERKNS_10SpokenPartElb(void*, const Listi::SpokenPart&, int64_t, bool);
extern "C" void __wrap__ZN5Listi11FolderMediaC1ERKNS_10SpokenPartElb(
    void* media, const Listi::SpokenPart& part, int64_t position, bool paused) {
  __real__ZN5Listi11FolderMediaC1ERKNS_10SpokenPartElb(media, part, position, paused);
  if (holdOpen.exchange(false)) {
    assert(paused);
    watchDiscard = true;
    release_sem(opened);
    assert(acquire_sem_etc(allowOpen, 1, B_RELATIVE_TIMEOUT, 10000000) == B_OK);
  }
}
extern "C" bool __real__ZN5Listi14SameSpokenFileERKNS_10SpokenPartE(const Listi::SpokenPart&);
extern "C" bool __wrap__ZN5Listi14SameSpokenFileERKNS_10SpokenPartE(const Listi::SpokenPart& part) {
  if (watchDiscard) staleLookup = true;
  return __real__ZN5Listi14SameSpokenFileERKNS_10SpokenPartE(part);
}

static std::atomic<bool> holdStop{false};
static sem_id stopEntered, allowStop, stopped;
extern "C" void __real__ZN12BSoundPlayer4StopEbb(void*, bool, bool);
extern "C" void __wrap__ZN12BSoundPlayer4StopEbb(void* output, bool block, bool flush) {
  const bool held = holdStop.exchange(false);
  if (held) {
    release_sem(stopEntered);
    assert(acquire_sem_etc(allowStop, 1, B_RELATIVE_TIMEOUT, 10000000) == B_OK);
  }
  __real__ZN12BSoundPlayer4StopEbb(output, block, flush);
  if (watchDiscard) {
    watchDiscard = false;
    release_sem(discarded);
  }
  if (held) release_sem(stopped);
}

// Hold one real classification at the native reader boundary while the test
// drives the browser. No wall-clock race or artificially large media needed.
static std::atomic<bool> armGate{false};
static sem_id probeEntered, releaseProbe, probeFinished;
extern "C" Listi::LocalMediaKind __real__ZN5Listi22ClassifyLocalMediaFileERKSsRK4stat(
    const std::string&, const struct stat&);
extern "C" Listi::LocalMediaKind __wrap__ZN5Listi22ClassifyLocalMediaFileERKSsRK4stat(
    const std::string& path, const struct stat& expected) {
  const bool hold = fs::path(path).filename() == "01 audio without suffix" && armGate.exchange(false);
  if (hold) {
    release_sem(probeEntered);
    assert(acquire_sem_etc(releaseProbe, 1, B_RELATIVE_TIMEOUT, 8000000) == B_OK);
  }
  const auto kind = __real__ZN5Listi22ClassifyLocalMediaFileERKSsRK4stat(path, expected);
  if (hold) release_sem(probeFinished);
  return kind;
}

template<class F> static void Expect(const char* label, F condition) {
  auto until = system_time() + 9000000;
  do {
    if (condition()) return;
    snooze(20000);
  } while (system_time() < until);
  throw std::runtime_error(label);
}

static bool VideoPixels(BWindow* window, BView* picture) {
  if (!picture || picture->IsHidden()) return false;
  // Sample the interior of the aspect-fitted test pattern, not a control,
  // a black letterbox bar, or the desktop. At least two saturated colors
  // in this central stripe demonstrate that the frame is actually painted.
  auto center = picture->ConvertToScreen(BPoint(picture->Bounds().Width()/2,
                                                picture->Bounds().Height()/2));
  const int half = int(std::min(picture->Bounds().Width(),
                                picture->Bounds().Height() * 1.5f) / 3);
  if (half < 1) return false;
  BRect stripe(center.x - half, center.y - 1, center.x + half - 1, center.y + 1);
  BBitmap pixels(BRect(0, 0, 2*half - 1, 2), B_RGB32);
  if (BScreen(window).ReadBitmap(&pixels, false, &stripe) != B_OK) return false;
  bool red = false, green = false, blue = false;
  for (int y = 0; y < 3; ++y) {
    const auto *line = static_cast<const uint8*>(pixels.Bits()) + y * pixels.BytesPerRow();
    for (int x = 0; x < 2*half; ++x) {
      const auto *p = line + 4*x;
      red |= p[2] > p[0] + 30 && p[2] > p[1] + 30;
      green |= p[1] > p[0] + 30 && p[1] > p[2] + 30;
      blue |= p[0] > p[1] + 30 && p[0] > p[2] + 30;
    }
  }
  return int(red) + int(green) + int(blue) >= 2;
}

static bool Playing(BWindow* w, BView* dock, bool video, bool prev, bool next) {
  BAutolock lock(w);
  const auto button = [&](const char* name) { return dynamic_cast<BButton*>(dock->FindView(name)); };
  auto *slider = dynamic_cast<BSlider*>(dock->FindView("position"));
  auto *picture = dock->FindView("video picture");
  return !dock->IsHidden() && button("Play") && TransportTip(button("Play")) == "Pause" &&
      slider && slider->IsEnabled() && slider->Value() > 0 &&
      button("Previous")->IsEnabled() == prev && button("Next")->IsEnabled() == next &&
      button("Full screen")->IsEnabled() == video && picture->IsHidden() != video &&
      (!video || VideoPixels(w, picture));
}

static void CheckVisiblePlaylist(const fs::path& root) {
  const auto folder = root / "Files menu";
  fs::create_directory(folder);
  // folder-audio.mp4 is four seconds of generated mono AAC silence. The
  // 0.15-second metadata fixture would end before native UI sampling.
  const std::map<std::string, fs::path> inputs{
      {"01 audio without suffix", "tests/spoken-playback-vorbis.ogg"},
      {"03 selected video.mp3", "tests/folder-motion.mp4"},
      {"05 audio container.mp4", "tests/folder-audio.mp4"}};
  for (const auto& [name, fixture] : inputs) fs::copy_file(fixture, folder/name);
  for (const auto* name : {"02 impostor.mp3", "04 impostor.mp4"})
    std::ofstream(folder/name) << "plain text, not decodable media";
  std::map<fs::path, fs::file_time_type> mtimes;
  for (const auto& file : fs::directory_iterator(folder))
    mtimes[file.path()] = file.last_write_time();

  Preferences prefs;
  prefs.workspace = Workspace::einn;
  prefs.SetPaneMode(0, 0);
  auto *w = CreateMainWindow(prefs, {}, {}, false, {}, false);
  auto &pane = dynamic_cast<Listi::PanelTools*>(w->FindView("first panel tools"))->Files();
  auto *dock = w->FindView("folder player");
  assert(dock);
  pane.Navigate(folder.c_str());
  w->Show();
  w->Activate();
  Expect("Files pane did not finish listing the corpus", [&] {
    BAutolock lock(w);
    return folder == pane.Path() && pane.LocationValid() && !pane.IsScanning();
  });
  { BAutolock lock(w); pane.Sort({0, true}); }
  const std::vector<std::string> expected{"01 audio without suffix", "02 impostor.mp3",
      "03 selected video.mp3", "04 impostor.mp4", "05 audio container.mp4"};
  Expect("observable sorted Files rows", [&] {
    BAutolock lock(w);
    std::vector<std::string> visible;
    for (auto *row : pane.DisplayedRows()) if (!row->parent) visible.push_back(row->name);
    return visible == expected;
  });
  auto menu = [&] {
    w->MenusBeginning();
    return static_cast<BMenuBar*>(w->FindView("menu"))->FindItem(Listi::kFolderPlay);
  };
  auto start = [&](const char *leaf) {
    BAutolock lock(w);
    pane.FocusList();
    assert(pane.MatchPattern(leaf, true) == 1 && pane.SelectedPath() == (folder / leaf).string());
    auto *item = menu();
    assert(item && item->IsEnabled() && static_cast<BInvoker*>(item)->Invoke() == B_OK);
  };
  auto pressDock = [&](const char *name) {
    BAutolock lock(w);
    auto *button = dynamic_cast<BButton*>(dock->FindView(name));
    assert(button && button->IsEnabled() && button->Invoke() == B_OK);
  };
  start("03 selected video.mp3");
  Expect("selected misleading .mp3 must play video with visible frame", [&] {
    return Playing(w, dock, true, true, true);
  });
  pressDock("Previous");
  Expect("previous playable row must be extensionless audio, not an invalid .mp3", [&] {
    return Playing(w, dock, false, false, true);
  });
  pressDock("Next");
  Expect("forward navigation returns to selected video", [&] {
    return Playing(w, dock, true, true, true);
  });
  pressDock("Next");
  Expect("last row must play audio-only MP4, never show Picture", [&] {
    return Playing(w, dock, false, true, false);
  });
  pressDock("Close");
  Expect("close player", [&] { BAutolock lock(w); return dock->IsHidden(); });

  opened = create_sem(0, "output created");
  allowOpen = create_sem(0, "complete open");
  discarded = create_sem(0, "stale output stopped");
  assert(opened >= 0 && allowOpen >= 0 && discarded >= 0);
  holdOpen = true;
  start("01 audio without suffix");
  assert(acquire_sem_etc(opened, 1, B_RELATIVE_TIMEOUT, 8000000) == B_OK);
  pressDock("Close");
  Expect("close during open", [&] { BAutolock lock(w); return dock->IsHidden(); });
  release_sem(allowOpen);
  assert(acquire_sem_etc(discarded, 1, B_RELATIVE_TIMEOUT, 5000000) == B_OK);
  assert(!staleLookup);
  delete_sem(discarded);
  delete_sem(allowOpen);
  delete_sem(opened);

  stopEntered = create_sem(0, "sound shutdown entered");
  allowStop = create_sem(0, "allow sound shutdown");
  stopped = create_sem(0, "sound shutdown finished");
  assert(stopEntered >= 0 && allowStop >= 0 && stopped >= 0);
  start("01 audio without suffix");
  Expect("active audio before replacement", [&] { return Playing(w, dock, false, false, true); });
  holdStop = true;
  start("03 selected video.mp3");
  assert(acquire_sem_etc(stopEntered, 1, B_RELATIVE_TIMEOUT, 8000000) == B_OK);
  BMessage ping(B_GET_PROPERTY), pong;
  ping.AddSpecifier("SourcePath");
  const auto sent = system_time();
  assert(BMessenger(w).SendMessage(&ping, &pong, 100000, 1000000) == B_OK);
  assert(system_time() - sent < 1200000 && std::string(pong.GetString("result", "")) == folder.string());
  start("05 audio container.mp4");
  release_sem(allowStop);
  assert(acquire_sem_etc(stopped, 1, B_RELATIVE_TIMEOUT, 5000000) == B_OK);
  Expect("latest request wins after slow shutdown", [&] { return Playing(w, dock, false, true, false); });
  pressDock("Close");
  Expect("close replaced stream", [&] { BAutolock lock(w); return dock->IsHidden(); });
  delete_sem(stopped);
  delete_sem(allowStop);
  delete_sem(stopEntered);

  probeEntered = create_sem(0, "classification started");
  releaseProbe = create_sem(0, "resume classification");
  probeFinished = create_sem(0, "classification completed");
  assert(probeEntered >= 0 && releaseProbe >= 0 && probeFinished >= 0);
  armGate = true;
  start("03 selected video.mp3");
  assert(acquire_sem_etc(probeEntered, 1, B_RELATIVE_TIMEOUT, 8000000) == B_OK);
  BMessage path(B_GET_PROPERTY), reply;
  path.AddSpecifier("SourcePath");
  assert(BMessenger(w).SendMessage(&path, &reply, 1000000, 1500000) == B_OK &&
         std::string(reply.GetString("result", "")) == folder.string());
  // A new Play request must retire the old scan even while the first probe
  // is still blocked. Queue it through the actual menu and wait for its handler.
  start("05 audio container.mp4");
  BMessage ready(B_GET_PROPERTY), ack;
  ready.AddSpecifier("SourcePath");
  assert(BMessenger(w).SendMessage(&ready, &ack, 1000000, 1500000) == B_OK);
  release_sem(releaseProbe);
  assert(acquire_sem_etc(probeFinished, 1, B_RELATIVE_TIMEOUT, 5000000) == B_OK);
  Expect("superseded scan must not start the old selected video", [&] {
    return Playing(w, dock, false, true, false);
  });

  armGate = true;
  start("03 selected video.mp3");
  assert(acquire_sem_etc(probeEntered, 1, B_RELATIVE_TIMEOUT, 8000000) == B_OK);
  Listi::embeddedPlaybackEnabled = false;
  BMessage off(kSharedPreferences);
  off.AddBool("embeddedPlayback", false);
  assert(w->PostMessage(&off) == B_OK);
  Expect("global off disables normal Play menu while probe is held", [&] {
    BAutolock lock(w); return !menu()->IsEnabled();
  });
  release_sem(releaseProbe);
  assert(acquire_sem_etc(probeFinished, 1, B_RELATIVE_TIMEOUT, 5000000) == B_OK);
  // A late result must not restart playback on the next window pulse.
  Expect("global off hides dock", [&] { BAutolock lock(w); return dock->IsHidden(); });
  for (int i = 0; i < 12; ++i) {
    snooze(50000);
    BAutolock lock(w);
    assert(dock->IsHidden() && !Floating());
  }
  assert(w->Lock());
  w->Quit();
  Listi::embeddedPlaybackEnabled = true;
  delete_sem(probeEntered);
  delete_sem(releaseProbe);
  delete_sem(probeFinished);
  for (const auto& [name, fixture] : inputs) assert(Bytes(folder/name) == Bytes(fixture));
  for (const auto* name : {"02 impostor.mp3", "04 impostor.mp4"})
    assert(Bytes(folder/name) == "plain text, not decodable media");
  for (const auto& [file, time] : mtimes) assert(fs::last_write_time(file) == time);
  std::cout << "PASS real Files playlist, video pixels, audio-only controls, held probe, "
               "global off and immutable corpus" << std::endl;
}

int main() {
  // Native Matroska and MP4 reader ticks, seek, and a valid variable rate.
  assert(Listi::VideoFrameTime(250, 1, 4) == 250000);
  assert(Listi::VideoFrameTime(1024, 1, 15) == 66666);
  assert(Listi::VideoFrameTime(4000, 16, 4) == 4000000);
  assert(Listi::VideoFrameTime(195000, 1, 4) == 195000);
  assert(Listi::VideoFrameTime(12000, 4, 0) == 12000);
  BApplication app("application/x-vnd.Listi-folder-play-test");
  assert(Listi::IsPlaybackName("track.FLAC") && Listi::IsPlaybackName("clip.MkV"));
  assert(!Listi::IsPlaybackName("clip.txt") && !Listi::IsPlaybackName(""));
  CheckVideo("tests/folder-motion.mp4");
  CheckVideo("tests/folder-silent.mp4");
  char tmp[] = "/tmp/listi-player-XXXXXX";
  assert(mkdtemp(tmp));
  fs::path folder(tmp);
  CheckVisiblePlaylist(fs::canonical(folder));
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
  auto* firstClose = dynamic_cast<BButton*>(window->FindView("Close"));
  assert(firstClose && firstClose->Message());
  BMessage oldClose(*firstClose->Message());
  window->Show();
  Wait([&]{ return Position(window) > 0 && Offset(window) > 0; });
  BMessage oldNext;
  {
    BAutolock lock(window);
    auto* nextButton = dynamic_cast<BButton*>(window->FindView("Next"));
    assert(nextButton && nextButton->IsEnabled());
    oldNext = *nextButton->Message();
  }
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
  // A title reply must arrive while the floating looper is still busy.
  auto whileBusy = [&](auto action) {
    BMessenger main(window);
    BMessage query(B_GET_PROPERTY), reply;
    query.AddSpecifier("Title");
    BAutolock busy(floating);
    assert(busy.IsLocked());
    action();
    assert(main.SendMessage(&query, &reply, 100000, 1000000) == B_OK);
    assert(std::string(reply.GetString("result", "")) == "Test dock");
  };
  auto compact = [&] {
    BAutolock lock(floating);
    auto* mini = dynamic_cast<BButton*>(floating->FindView("Mini player"));
    assert(mini);
    return std::string(mini->Label()) == "↗";
  };
  whileBusy([&]{ Press(floating, "Mini player"); });
  Wait(compact);
  Press(floating, "Mini player");
  Wait([&]{ return !compact(); });
  Press(floating, "Play");
  BMessenger player(dock);
  whileBusy([&]{
    BMessage pulse('fmtk');
    assert(player.SendMessage(&pulse, static_cast<BHandler*>(nullptr), 100000) == B_OK);
  });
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
    dock->MessageReceived(&oldClose);
    assert(!dock->IsHidden(dock));
  }
  Wait([&]{ return Label(window) == "Pause" && Position(window) > 0; });
  {
    BAutolock lock(window);
    Listi::PlayFolder(dock, tmp, {&rows[0]}, rows[0].path);
  }
  Wait([&]{ return Label(window) == "Pause" && Position(window) > 0; });
  {
    BAutolock lock(window);
    dock->MessageReceived(&oldNext);
    Listi::SpokenPart playing{};
    assert(Listi::CurrentFolderTrack(dock, playing) && playing.path == rows[0].path);
  }
  Press(window, "Close");
  Wait([&]{ BAutolock lock(window); return dock->IsHidden(dock); });
  {
    BAutolock lock(window);
    Listi::PlayFolder(dock, tmp, {&rows[0]}, rows[0].path);
  }
  Wait([&]{ return Label(window) == "Pause" && Position(window) > 0; });
  Press(window, "Detach");
  Wait([]{ return Floating() != nullptr; });
  floating = Floating();
  whileBusy([&]{ assert(!floating->QuitRequested()); });
  Wait([]{ return !Floating(); });
  Wait([&]{ BAutolock lock(window); return dock->IsHidden(dock); });
  // Exercise a prepared queue, picture menu action and floating controls for silent video.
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
    Listi::SpokenPart clip{videoRow.path, Listi::MusicFileStamp(st), "Silent", ""};
    Listi::PlayTracks(dock, {clip}, 1);
    assert(dock->IsHidden(dock));
    Listi::PlayTracks(dock, {clip}, 0);
  }
  Wait([&]{ return Playing(window, dock, true, false, false); });
  Press(window, "Play");
  Wait([&]{ return Label(window) == "Play"; });
  const int held = Position(window);
  Press(window, "Full screen");
  Wait([] {
    auto* w = Floating();
    if (!w) return false;
    BAutolock lock(w);
    BScreen screen(w);
    return screen.IsValid() && w->Frame() == screen.Frame() &&
        VideoPixels(w, w->FindView("video picture"));
  });
  assert(Position(Floating()) == held);
  {
    auto* w = Floating();
    BAutolock lock(w);
    auto* video = w->FindView("video picture");
    auto* bar = w->FindView("playback bar");
    assert(video->Bounds() == w->Bounds() && bar->Parent() == video);
  }
  BMessage escape(B_KEY_DOWN);
  escape.AddString("bytes", "\x1b");
  assert(Floating()->PostMessage(&escape) == B_OK);
  Wait([&] { return !Floating() && Position(window) == held && Label(window) == "Play"; });
  assert(BMessenger(dock).SendMessage('fmvi') == B_OK);
  Wait([&]{
    BAutolock lock(window);
    auto* image = window->FindView("video picture");
    return image->IsHidden(image);
  });
  Press(window, "Detach");
  Wait([]{ return Floating() != nullptr; });
  assert(BMessenger(dock).SendMessage('fmvi') == B_OK);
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
