// SPDX-License-Identifier: MIT
#include "FolderPlayer.h"
#include "DisplayPathBytes.h"
#include "MusicRecognitionStore.h"
#include "MusicTags.h"
#include "PaneModel.h"
#include "SpokenPlayback.h"
#include <Button.h>
#include <LayoutBuilder.h>
#include <MessageRunner.h>
#include <Messenger.h>
#include <GroupLayout.h>
#include <Window.h>
#include <filesystem>
#include <Slider.h>
#include <Autolock.h>
#include <algorithm>

namespace Listi {
namespace {
constexpr uint32 previous = 'fmpr', toggle = 'fmtg', next = 'fmnx', tick = 'fmtk',
                 seek = 'fmsk', detach = 'fmdt', closePlayer = 'fmcl';

class Marquee : public BView {
public:
  Marquee() : BView("track", B_WILL_DRAW) {
    SetExplicitMinSize(BSize(72, 20));
    SetExplicitPreferredSize(BSize(180, 20));
  }
  void AttachedToWindow() override { BView::AttachedToWindow(); AdoptParentColors(); }
  void Update(const std::string& name) {
    const float width = StringWidth(name.c_str());
    if (name != text || width <= Bounds().Width()) offset = 0;
    else if ((offset += 4) > width + 20) offset = 0;
    text = name;
    ScrollTo(offset, 0);
    Invalidate();
  }
  void Draw(BRect) override {
    font_height font;
    GetFontHeight(&font);
    DrawString(text.c_str(), BPoint(0, (Bounds().Height()+font.ascent-font.descent)/2));
  }
private:
  std::string text;
  float offset = 0;
};

class Controls : public BGroupView {
public:
  Marquee* title = new Marquee;
  BSlider* slider = new BSlider("position", nullptr, new BMessage(seek), 0, 1000, B_HORIZONTAL);
  BButton *back, *pause, *forward;
  Controls(BHandler* target, bool floating) : BGroupView("folder controls", B_HORIZONTAL, 4) {
    auto button = [&](const char* label, uint32 action) {
      auto* b = new BButton(label, label, new BMessage(action));
      b->SetTarget(target);
      return b;
    };
    slider->SetTarget(target);
    BLayoutBuilder::Group<>(this).SetInsets(4)
      .Add(title).Add(back = button("Previous", previous)).Add(pause = button("Play", toggle))
      .Add(slider).Add(forward = button("Next", next))
      .Add(button(floating ? "Attach" : "Detach", detach)).Add(button("Close", closePlayer));
  }
};

class Floating : public BWindow {
public:
  Floating(BMessenger owner) : BWindow(BRect(120,120,800,180), "Folder player", B_TITLED_WINDOW,
      B_AUTO_UPDATE_SIZE_LIMITS | B_NOT_ZOOMABLE), owner(owner) {}
  bool QuitRequested() override { owner.SendMessage(closePlayer); return false; }
private:
  BMessenger owner;
};

class Player : public BGroupView {
public:
  Player() : BGroupView("folder player", B_HORIZONTAL, 0) { Hide(); }
  ~Player() override { CloseFloating(); }
  void Play(const std::string& folder, const std::vector<PaneEntry*>& rows, const std::string& selected) {
    CloseFloating();
    audio.reset();
    tracks.clear();
    index = 0;
    auto parent = std::filesystem::path(folder).lexically_normal();
    if (!parent.has_filename() && parent != parent.root_path()) parent = parent.parent_path();
    for (const auto* row : rows) {
      if (!row || row->parent || row->directory || !IsMusicFilename(row->name) ||
          std::filesystem::path(row->path).parent_path() != parent)
        continue;
      struct stat st{};
      if (lstat(row->path.c_str(), &st) || !S_ISREG(st.st_mode) ||
          row->device != st.st_dev || row->node != st.st_ino) continue;
      if (row->path == selected) index = tracks.size();
      tracks.push_back({row->path, MusicFileStamp(st), row->name, ""});
    }
    if (!dock) {
      dock = new Controls(this, false);
      GroupLayout()->AddView(dock);
    }
    if (IsHidden(this)) Show();
    BMessage pulse(tick);
    timer = std::make_unique<BMessageRunner>(BMessenger(this), &pulse, 150000);
    Start();
    Refresh();
  }
  void MessageReceived(BMessage* msg) override {
    if (!timer) { BGroupView::MessageReceived(msg); return; }
    switch (msg->what) {
      case previous: if (index > 0) { --index; Start(); } break;
      case next: Advance(); break;
      case toggle:
        if (!audio) Start();
        else { paused = !paused; audio->Pause(paused); }
        break;
      case seek:
        if (audio && audio->DurationMs() > 0) {
          auto value = std::clamp(msg->GetInt32("be:value", 0), int32(0), int32(1000));
          Start(std::min(audio->DurationMs()-1, audio->DurationMs()*value/1000), paused);
        }
        break;
      case detach:
        if (floating) { CloseFloating(); Show(); }
        else {
          floating = new Floating(BMessenger(this));
          external = new Controls(this, true);
          BLayoutBuilder::Group<>(floating, B_HORIZONTAL).Add(external);
          floating->Show();
          Hide();
        }
        break;
      case closePlayer:
        CloseFloating();
        timer.reset();
        audio.reset();
        tracks.clear();
        if (!IsHidden(this)) Hide();
        return;
      case tick:
        if (audio && (!SameSpokenFile(tracks[index]) || audio->Failed()))
          Stop("File changed or could not be decoded");
        else if ((audio && audio->Ended() && !paused) || skip) Advance();
        break;
      default: BGroupView::MessageReceived(msg); return;
    }
    Refresh();
  }
private:
  std::vector<SpokenPart> tracks;
  size_t index = 0;
  bool paused = false, skip = false;
  Controls *dock = nullptr, *external = nullptr;
  Floating* floating = nullptr;
  std::string status;
  std::unique_ptr<SpokenPlayback> audio;
  std::unique_ptr<BMessageRunner> timer;
  void CloseFloating() {
    if (floating && floating->Lock()) floating->Quit();
    floating = nullptr;
    external = nullptr;
  }
  void Stop(const std::string& message) {
    audio.reset();
    paused = skip = false;
    status = message;
  }
  void Start(int64_t position = 0, bool keepPaused = false) {
    Stop("No visible music files");
    if (tracks.empty()) return;
    try {
      audio = std::make_unique<SpokenPlayback>(tracks[index], position, 0, keepPaused);
      paused = keepPaused;
      status.clear();
    } catch (const AudioOutputError& e) {
      Stop(e.what());
    } catch (const std::exception&) {
      Stop("Cannot play this file");
      skip = index + 1 < tracks.size();
    }
  }
  void Advance() {
    if (index + 1 < tracks.size()) { ++index; Start(); }
    else Stop("Finished");
  }
  void Refresh() {
    if (!dock) return;
    BAutolock lock(floating ? static_cast<BLooper*>(floating) : Looper());
    if (!lock.IsLocked()) return;
    auto* controls = floating ? external : dock;
    auto name = tracks.empty() ? "" : DisplayPathBytes(tracks[index].title);
    controls->title->Update(status.empty() ? name : status + (name.empty() ? "" : ": " + name));
    controls->pause->SetLabel(audio && !paused ? "Pause" : "Play");
    controls->pause->SetEnabled(!tracks.empty());
    controls->back->SetEnabled(index > 0);
    controls->forward->SetEnabled(index + 1 < tracks.size());
    const auto duration = audio ? audio->DurationMs() : 0;
    controls->slider->SetEnabled(duration > 0);
    BPoint pointer;
    uint32 buttons = 0;
    controls->slider->GetMouse(&pointer, &buttons, false);
    if (!buttons) controls->slider->SetValue(duration > 0 ? 1000 * audio->PositionMs() / duration : 0);
  }
};
}
BGroupView* CreateFolderPlayer() { return new Player; }
void PlayFolder(BGroupView* player, const std::string& folder, const std::vector<PaneEntry*>& rows,
                const std::string& selected) {
  static_cast<Player*>(player)->Play(folder, rows, selected);
}
}
