// SPDX-License-Identifier: MIT
#include "PlaybackPolicy.h"
#include "FolderPlayer.h"
#include "DisplayPathBytes.h"
#include "FolderPlaylist.h"
#include "UnavailableVolume.h"
#include "FolderMedia.h"
#include <Button.h>
#include <LayoutBuilder.h>
#include <MessageRunner.h>
#include <Messenger.h>
#include <GroupLayout.h>
#include <Window.h>
#include <Slider.h>
#include <Autolock.h>
#include <algorithm>
#include <Catalog.h>

#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "FolderPlayer"


namespace Listi {
namespace {
constexpr uint32 previous = 'fmpr', toggle = 'fmtg', next = 'fmnx', tick = 'fmtk',
                 pictureToggle = 'fmvi', seek = 'fmsk', detach = 'fmdt', closePlayer = 'fmcl';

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
    else if ((offset += 1) > width + 20) offset = 0;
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

class PictureView : public BView {
public:
  PictureView() : BView("video picture", B_WILL_DRAW | B_FULL_UPDATE_ON_RESIZE) {
    SetExplicitMinSize(BSize(96, 72));
    SetExplicitMaxSize(BSize(192, 108));
    SetViewColor(0, 0, 0);
    Hide();
  }
  void Present(std::shared_ptr<BBitmap> frame) {
    if (picture == frame) return;
    picture = std::move(frame);
    Invalidate();
  }
  void Draw(BRect) override {
    if (!picture) return;
    const auto src = picture->Bounds();
    const auto area = Bounds();
    const auto scale = std::min((area.Width()+1)/(src.Width()+1), (area.Height()+1)/(src.Height()+1));
    BRect dest(0, 0, (src.Width()+1)*scale-1, (src.Height()+1)*scale-1);
    dest.OffsetTo((area.Width()-dest.Width())/2, (area.Height()-dest.Height())/2);
    DrawBitmap(picture.get(), src, dest);
  }
private:
  std::shared_ptr<BBitmap> picture;
};

class Controls : public BGroupView {
public:
  Marquee* title = new Marquee;
  BSlider* slider = new BSlider("position", nullptr, new BMessage(seek), 0, 1000, B_HORIZONTAL);
  PictureView* image = new PictureView;
  BButton *back, *pause, *forward, *video;
  Controls(BHandler* target, bool floating) : BGroupView("folder controls", B_HORIZONTAL, 4) {
    auto button = [&](const char* label, uint32 action) {
      auto* b = new BButton(label, label, new BMessage(action));
      b->SetTarget(target);
      return b;
    };
    slider->SetTarget(target);
    BLayoutBuilder::Group<>(this).SetInsets(4)
      .Add(image).Add(video = button("Picture", pictureToggle)).Add(title).Add(back = button("Previous", previous)).Add(pause = button("Play", toggle))
      .Add(slider).Add(forward = button("Next", next))
      .Add(button(floating ? "Attach" : "Detach", detach)).Add(button("Close", closePlayer));
  }
};

class Floating : public BWindow {
public:
  Floating(BMessenger owner) : BWindow(BRect(120,120,800,180), B_TRANSLATE("Folder player"), B_TITLED_WINDOW,
      B_AUTO_UPDATE_SIZE_LIMITS | B_NOT_ZOOMABLE), owner(owner) {}
  bool QuitRequested() override { owner.SendMessage(closePlayer); return false; }
private:
  BMessenger owner;
};

class Player : public BGroupView {
public:
  Player() : BGroupView("folder player", B_HORIZONTAL, 0) { Hide(); }
  ~Player() override { CloseFloating(); }
  void DetachedFromWindow() override {
    Close();
    BGroupView::DetachedFromWindow();
  }
  void Play(const std::string& folder, const std::vector<PaneEntry*>& rows, const std::string& selected) {
    Close();
    if (!embeddedPlaybackEnabled) return;
    if (!dock) {
      dock = new Controls(this, false);
      GroupLayout()->AddView(dock);
    }
    if (IsHidden(this)) Show();
    BMessage pulse(tick);
    timer = std::make_unique<BMessageRunner>(BMessenger(this), &pulse, 33333);
    if (timer->InitCheck() != B_OK) Stop("Cannot start playback controls");
    else {
      try {
        scan = std::make_unique<FolderPlaylistScan>(folder, rows, selected);
        status = "Checking visible media…";
      } catch (const std::exception& error) { Stop(error.what()); }
    }
    Refresh();
  }
  void Close() {
    CloseFloating();
    timer.reset();
    scan.reset();
    Stop("");
    tracks.clear();
    index = 0;
    if (dock) dock->image->Present(nullptr);
    if (!IsHidden(this)) Hide();
  }
  void MessageReceived(BMessage* msg) override {
    if (!timer) { BGroupView::MessageReceived(msg); return; }
    switch (embeddedPlaybackEnabled ? msg->what : closePlayer) {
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
      case pictureToggle: showPicture = !showPicture; break;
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
      case closePlayer: Close(); return;
      case tick:
        if (scan) {
          if (!scan->Ready()) return;
          try {
            auto playlist = scan->Take();
            scan.reset();
            tracks = std::move(playlist.tracks);
            index = playlist.index;
            Start();
          } catch (const Cancelled&) {
            Close();
            return;
          } catch (const std::exception& error) {
            scan.reset();
            Stop(error.what());
          }
          break;
        }
        if (audio) {
          try { audio->UpdatePicture(); }
          catch (const std::exception& e) { Stop(e.what()); }
        }
        if (audio && (!SameSpokenFile(tracks[index]) || audio->Failed()))
          Stop("File changed or could not be decoded");
        else if ((audio && audio->Ended() && !paused) || skip) Advance();
        break;
      default: BGroupView::MessageReceived(msg); return;
    }
    Refresh();
  }
private:
  std::unique_ptr<FolderPlaylistScan> scan;
  std::vector<SpokenPart> tracks;
  size_t index = 0;
  bool paused = false, skip = false, showPicture = true;
  Controls *dock = nullptr, *external = nullptr;
  Floating* floating = nullptr;
  std::string status;
  std::unique_ptr<FolderMedia> audio;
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
    if (!embeddedPlaybackEnabled) { Close(); return; }
    Stop("No visible media files");
    if (tracks.empty()) return;
    try {
      audio = std::make_unique<FolderMedia>(tracks[index], position, keepPaused);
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
    const bool hasVideo = audio && audio->HasVideo();
    if (hasVideo == controls->video->IsHidden(controls->video)) {
      if (hasVideo) controls->video->Show(); else controls->video->Hide();
    }
    const bool visible = hasVideo && showPicture;
    if (visible == controls->image->IsHidden(controls->image)) {
      if (visible) controls->image->Show(); else controls->image->Hide();
    }
    controls->image->Present(visible ? audio->Picture() : nullptr);
    auto name = tracks.empty() ? "" : DisplayPathBytes(tracks[index].title);
    controls->title->Update(status.empty() ? name : status + (name.empty() ? "" : ": " + name));
    controls->pause->SetLabel(audio && !paused ? B_TRANSLATE("Pause") : B_TRANSLATE("Play"));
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
void StopFolderPlayback(BGroupView* player) { static_cast<Player*>(player)->Close(); }
void PlayFolder(BGroupView* player, const std::string& folder, const std::vector<PaneEntry*>& rows,
                const std::string& selected) {
  static_cast<Player*>(player)->Play(folder, rows, selected);
}
}
