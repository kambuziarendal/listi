// SPDX-License-Identifier: MIT
#include "PluginLoader.h"
#include "MusicTags.h"
#include "AudioMetadata.h"
#include "InspectorContent.h"
#include "PlaybackPolicy.h"
#include "MediaSessionPolicy.h"
#include "FolderPlayer.h"
#include "AlbumArtwork.h"
#include "PanelTools.h"
#include "DisplayPathBytes.h"
#include "FolderPlaylist.h"
#include "UnavailableVolume.h"
#include "FolderPlaybackSession.h"
#include "PlayerSubtitles.h"
#include <Button.h>
#include <MenuItem.h>
#include <PopUpMenu.h>
#include <StringView.h>
#include <LayoutBuilder.h>
#include <MessageRunner.h>
#include <Messenger.h>
#include <GroupLayout.h>
#include <Window.h>
#include <Screen.h>
#include <Slider.h>
#include <algorithm>
#include <Catalog.h>

#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "FolderPlayer"


namespace Listi {
namespace {
constexpr uint32 rewindTen = 'fmrv', forwardTen = 'fmfw', previous = 'fmpr', toggle = 'fmtg', next = 'fmnx', tick = 'fmtk',
                 pictureToggle = 'fmvi', seek = 'fmsk', detach = 'fmdt', closePlayer = 'fmcl',
                 fullscreen = 'fmfs', mediaMode = 'fmmd', miniPlayer = 'fmmi';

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

void SendPlayerAction(BMessenger owner, uint32 what, int64 epoch) {
  BMessage action(what);
  if (action.AddInt64("playerCloseEpoch", epoch) == B_OK) owner.SendMessage(&action);
}

bool VideoKey(BMessage* message, BMessenger owner, bool screen, int64 epoch) {
  if (!message || message->what != B_KEY_DOWN ||
      (message->GetInt32("modifiers", 0) & (B_COMMAND_KEY | B_CONTROL_KEY | B_OPTION_KEY))) return false;
  const char* bytes = message->GetString("bytes", "");
  uint32 action = 0;
  switch (*bytes) {
    case B_ESCAPE: if (!screen) return false; action = fullscreen; break;
    case 'f': case 'F': action = fullscreen; break;
    case ' ': action = toggle; break;
    case B_LEFT_ARROW: action = rewindTen; break;
    case B_RIGHT_ARROW: action = forwardTen; break;
    default: return false;
  }
  if (!message->GetInt32("be:key_repeat", 0) || action == rewindTen || action == forwardTen)
    SendPlayerAction(owner, action, epoch);
  return true;
}

void PictureMenu(BPoint where, BMessenger owner, bool shown, int64 epoch) {
  auto* menu = new BPopUpMenu("picture", false, false);
  auto* item = new BMenuItem(B_TRANSLATE("Picture"), new BMessage(pictureToggle));
  item->Message()->SetInt64("playerCloseEpoch", epoch);
  item->SetMarked(shown);
  item->SetTarget(owner);
  menu->AddItem(item);
  menu->SetAsyncAutoDestruct(true);
  menu->Go(where, true, true, true);
}

class PictureView : public BView {
public:
  int64 epoch = 0;
  PictureView(BHandler* target, bool large, bool screen)
      : BView("video picture", B_WILL_DRAW | B_FULL_UPDATE_ON_RESIZE | B_FRAME_EVENTS),
        owner(target), screen(screen) {
    SetExplicitMinSize(BSize(96, 72));
    if (!large) SetExplicitMaxSize(BSize(192, 108));
    SetViewColor(B_TRANSPARENT_COLOR);
    Hide();
  }
  void MouseDown(BPoint where) override {
    auto* msg = Window()->CurrentMessage();
    if (msg->GetInt32("buttons", 0) & B_SECONDARY_MOUSE_BUTTON) {
      if (!screen) PictureMenu(ConvertToScreen(where), owner, true, epoch);
      return;
    }
    MakeFocus();
    if (msg->GetInt32("clicks", 0) == 2) SendPlayerAction(owner, fullscreen, epoch);
  }
  void KeyDown(const char* bytes, int32 count) override {
    if (!VideoKey(Window()->CurrentMessage(), owner, screen, epoch)) BView::KeyDown(bytes, count);
  }
  void Overlay(BView* bar) {
    overlay = bar;
    AddChild(bar);
    bar->Hide();
  }
  void FrameResized(float w, float h) override {
    if (!overlay) return;
    overlay->ResizeTo(w, 85);
    overlay->MoveTo(0, h-85);
  }
  void UpdateOverlay() {
    if (!overlay) return;
    BPoint mouse;
    uint32 buttons;
    GetMouse(&mouse, &buttons, false);
    if (!sampled) {
      sampled = true;
      FrameResized(Bounds().Width(), Bounds().Height());
    } else if (mouse != last) until = system_time() + 2000000;
    last = mouse;
    const bool visible = system_time() < until ||
        (!overlay->IsHidden(overlay) && (overlay->Frame().Contains(mouse) || buttons));
    if (visible == overlay->IsHidden(overlay)) {
      if (visible) overlay->Show(); else overlay->Hide();
      Invalidate();
    }
  }
  void Present(std::shared_ptr<BBitmap> frame, std::string_view text = {}) {
    UpdateOverlay();
    if (picture == frame && text == caption) return;
    caption = text;
    picture = std::move(frame);
    Invalidate();
  }
  void Draw(BRect) override {
    const auto area = Bounds();
    SetHighColor(0,0,0);
    FillRect(area);
    if (!picture) return;
    const auto src = picture->Bounds();
    const auto scale = std::min((area.Width()+1)/(src.Width()+1), (area.Height()+1)/(src.Height()+1));
    BRect dest(0, 0, (src.Width()+1)*scale-1, (src.Height()+1)*scale-1);
    dest.OffsetTo((area.Width()-dest.Width())/2, (area.Height()-dest.Height())/2);
    DrawBitmap(picture.get(), src, dest);
    DrawSubtitles(*this, caption, overlay && !overlay->IsHidden(overlay) ? 86 : 0);
  }
private:
  BMessenger owner;
  bool screen, sampled = false;
  BPoint last;
  bigtime_t until = 0;
  BView* overlay = nullptr;
  std::string caption;
  std::shared_ptr<BBitmap> picture;
};

// Keep intrinsic button widths independent of layout weights and translated labels.
class Transport : public BButton {
public:
  using BButton::IsTracking;
  Transport(const char* name, uint32 action) : BButton(name, "", new BMessage(action)), action(action) {}
  bool playing = false;
  void Draw(BRect update) override {
    BButton::Draw(update);
    PushState();
    SetHighColor(IsEnabled() ? ui_color(B_CONTROL_TEXT_COLOR) : tint_color(ui_color(B_CONTROL_BACKGROUND_COLOR), B_DARKEN_2_TINT));
    const BPoint c(int(Bounds().Width()/2), int(Bounds().Height()/2));
    const int dir = action == previous ? -1 : 1;
    if (action == toggle && playing) {
      for (int x : {-4, 2}) FillRect(BRect(c.x+x,c.y-5,c.x+x+2,c.y+5));
    } else {
      FillTriangle(c+BPoint(-4*dir,-5), c+BPoint(-4*dir,5), c+BPoint(4*dir,0));
      if (action != toggle) StrokeLine(c+BPoint(5*dir,-5), c+BPoint(5*dir,5));
    }
    PopState();
  }
private:
  uint32 action;
};

class PositionSlider : public BSlider {
public:
  using BSlider::BSlider;
  using BSlider::IsTracking;
};

class Bar : public BView {
public:
  Marquee* title = new Marquee;
  PositionSlider* slider = new PositionSlider("position", nullptr, new BMessage(seek), 0, 1000, B_HORIZONTAL);
  BStringView *elapsed = new BStringView("elapsed","0:00:00"), *total = new BStringView("total","0:00:00");
  Transport *back, *pause, *forward;
  BButton *full, *srt, *mode = nullptr, *attach, *close;
  BButton* mini = nullptr;
  bool canRestore = false;
  Bar(BHandler* target, bool floating, bool screen, bool panel)
      : BView("playback bar", B_WILL_DRAW | B_FRAME_EVENTS), owner(target) {
    SetExplicitMinSize(BSize(325,85));
    SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED,85));
    SetExplicitPreferredSize(BSize(500,85));
    auto add = [&](BButton* b, const char* tip) {
      b->SetToolTip(tip);
      b->SetTarget(target);
      AddChild(b);
    };
    AddChild(title);
    AddChild(slider);
    slider->SetTarget(target);
    AddChild(elapsed);
    AddChild(total);
    total->SetAlignment(B_ALIGN_RIGHT);
    add(back = new Transport("Previous", previous), B_TRANSLATE("Previous"));
    add(pause = new Transport("Play", toggle), B_TRANSLATE("Play"));
    add(forward = new Transport("Next", next), B_TRANSLATE("Next"));
    if (!screen) {
      add(mini = new BButton("Mini player", "▣", new BMessage(miniPlayer)), B_TRANSLATE("Mini player"));
      mini->Hide();
    }
    add(srt = new BButton("SRT", B_TRANSLATE("SRT"), new BMessage(PlayerSubtitles::Menu)), B_TRANSLATE("Subtitles"));
    if (!floating)
      add(mode = new BButton(panel ? "Dock" : "Media Mode", panel ? "↓" : "▥", new BMessage(mediaMode)),
          panel ? B_TRANSLATE("Dock") : B_TRANSLATE("Media Mode"));
    add(full = new BButton(screen ? "Exit full screen" : "Full screen", screen ? "↙" : "↗", new BMessage(fullscreen)),
        screen ? B_TRANSLATE("Exit full screen") : B_TRANSLATE("Full screen"));
    add(attach = new BButton(floating ? "Attach" : "Detach", floating ? "↲" : "↱", new BMessage(detach)),
        floating ? B_TRANSLATE("Attach") : B_TRANSLATE("Detach"));
    add(close = new BButton("Close", "×", new BMessage(closePlayer)), B_TRANSLATE("Close"));
  }
  void AttachedToWindow() override {
    BView::AttachedToWindow();
    SetViewColor(ui_color(B_PANEL_BACKGROUND_COLOR));
    FrameResized(Bounds().Width(), Bounds().Height());
  }
  void MouseDown(BPoint where) override {
    if (canRestore && (Window()->CurrentMessage()->GetInt32("buttons",0) & B_SECONDARY_MOUSE_BUTTON))
      PictureMenu(ConvertToScreen(where), owner, false,
                  close->Message()->GetInt64("playerCloseEpoch", -1));
  }
  void FrameResized(float w, float) override {
    auto place = [](BView* v, float x, float y, float width, float height) {
      v->MoveTo(x,y);
      v->ResizeTo(std::max(1.f,width-1),height-1);
    };
    place(elapsed,4,1,66,23);
    place(slider,74,1,w-148,25);
    place(total,w-70,1,66,23);
    const float right = w - (mode ? 184 : 151);
    const float center = std::min(float(int(w/2)-51),right-110);
    const bool narrow = center < 165;
    place(title,4,narrow?27:48,narrow?w-8:center-10,21);
    place(back,center,51,32,28);
    place(pause,center+35,51,32,28);
    place(forward,center+70,51,32,28);
    float x = right;
    if (mini) place(mini,x,51,47,28);
    place(srt,x,51,47,28); x+=50;
    if (mode) { place(mode,x,51,30,28); x+=33; }
    place(full,x,51,30,28);
    place(attach,x+33,51,30,28);
    place(close,x+66,51,30,28);
  }
private:
  BMessenger owner;
};

class Controls : public BGroupView {
public:
  PictureView* image;
  Bar* bar;
  Controls(BHandler* target, bool floating, bool screen = false, bool panel = false)
      : BGroupView("folder controls", floating || panel ? B_VERTICAL : B_HORIZONTAL, screen ? 0 : 4),
        image(new PictureView(target, floating || panel, screen)),
        bar(new Bar(target, floating, screen, panel)) {
    BLayoutBuilder::Group<> layout(this);
    layout.SetInsets(screen ? 0 : 4);
    layout.Add(image, floating || panel ? 1 : 0);
    if (screen) image->Overlay(bar);
    else layout.Add(bar, floating || panel ? 0 : 1);
  }
};

class Floating : public BWindow {
public:
  Floating(BMessenger owner, bool screen, BRect frame, int64 epoch)
      : BWindow(frame, B_TRANSLATE("Folder player"),
          screen ? B_NO_BORDER_WINDOW_LOOK : B_TITLED_WINDOW_LOOK, B_NORMAL_WINDOW_FEEL,
          screen ? B_NOT_MOVABLE | B_NOT_RESIZABLE | B_NOT_ZOOMABLE
                 : B_AUTO_UPDATE_SIZE_LIMITS | B_NOT_ZOOMABLE),
        owner(owner), screen(screen), epoch(epoch) {}
  bool QuitRequested() override {
    BMessage request(screen ? fullscreen : closePlayer);
    request.SetInt64("playerCloseEpoch", epoch);
    owner.SendMessage(&request);
    return false;
  }
  void DispatchMessage(BMessage* message, BHandler* target) override {
    if (VideoKey(message, owner, screen, epoch)) return;
    BWindow::DispatchMessage(message, target);
  }
private:
  BMessenger owner;
  bool screen;
  const int64 epoch;
};

class Player : public BGroupView {
public:
  Player() : BGroupView("folder player", B_HORIZONTAL, 0) { Hide(); }
  ~Player() override {
    if (floating) session.Stop();
    CloseFloating();
  }
  void DetachedFromWindow() override {
    Close();
    BGroupView::DetachedFromWindow();
  }
  void Play(const std::string& folder, const std::vector<PaneEntry*>& rows, const std::string& selected, PanelTools* opposite) {
    if (!Begin(opposite)) return;
    try {
      scan = std::make_unique<FolderPlaylistScan>(folder, rows, selected);
      status = B_TRANSLATE("Checking visible media…");
    } catch (const std::exception& error) { Stop(error.what()); }
    Refresh();
  }
  bool CurrentTrack(SpokenPart& result) const {
    if (!sessionActive || index >= tracks.size()) return false;
    result = tracks[index];
    return true;
  }
  void PlayQueue(std::vector<SpokenPart> queue, size_t selected, PanelTools* opposite,
                 std::shared_ptr<const BBitmap> cover = {}) {
    if (selected >= queue.size() || !Begin(opposite)) return;
    albumArt = std::move(cover);
    tracks = std::move(queue);
    index = selected;
    Start();
    Refresh();
  }
  bool Begin(PanelTools* opposite) {
    // Replacing a docked queue must not hide and relayout the window.
    const bool reuse = embeddedPlaybackEnabled && timer && dock && !floating &&
                       !inPanel && !IsHidden(this);
    ResetPlayer(reuse);
    destination = BMessenger(opposite);
    if (!embeddedPlaybackEnabled) return false;
    if (!dock) {
      dock = new Controls(this, false);
      GroupLayout()->AddView(dock);
    }
    if (IsHidden(this)) Show();
    BindClose(dock);
    if (reuse) return true;
    BMessage pulse(tick);
    timer = std::make_unique<BMessageRunner>(BMessenger(this), &pulse, 33333);
    if (timer->InitCheck() == B_OK) return true;
    timer.reset();
    Stop(B_TRANSLATE("Cannot start playback controls"));
    Refresh();
    return false;
  }
  void Close() { ResetPlayer(false); }
  void ResetPlayer(bool reuse, bool deferBusy = false) {
    // Window teardown can wait for the floating looper. Silence the old
    // stream first, but keep its cover alive until the window is gone.
    if (!closePending) Stop("");
    LeavePanel();
    destination = BMessenger();
    returnToPanel = false;
    const bool wasFloating = floating != nullptr;
    // Explicit close may retry on the timer. Owner teardown cannot.
    if (!CloseFloating(deferBusy)) {
      closePending = true;
      return;
    }
    closePending = false;
    albumArt.reset();
    if (wasFloating) RestoreFocus();
    subtitles.Reset();
    if (!reuse) timer.reset();
    scan.reset();
    tracks.clear();
    index = 0;
    if (dock) dock->image->Present(nullptr);
    if (!reuse && !IsHidden(this)) Hide();
  }
  void MessageReceived(BMessage* msg) override {
    if (!timer) { BGroupView::MessageReceived(msg); return; }
    if (closePending) {
      if (msg->what == tick) ResetPlayer(false, true);
      return;
    }
    // A delayed control action belongs to the queue and surface that issued it.
    // The panel can leave Media before the next tick rebinds the dock.
    SyncPanel();
    if (embeddedPlaybackEnabled && (msg->what == closePlayer || msg->HasInt64("playerCloseEpoch")) &&
        msg->GetInt64("playerCloseEpoch", -1) != closeEpoch)
      return;
    switch (embeddedPlaybackEnabled ? msg->what : closePlayer) {
      case previous: {
        const auto back = Adjacent(-1);
        if (back < tracks.size()) { index = back; Start(); }
        break;
      }
      case next: Advance(); break;
      case toggle:
        // Button releases belong to the displayed track. Space is a
        // window-level shortcut and deliberately carries no track number.
        if (msg->HasInt64("playerTrackEpoch") &&
            msg->GetInt64("playerTrackEpoch", -1) != trackEpoch) break;
        if (!sessionActive) Start();
        else if (frame.ready) { paused = !paused; session.Pause(paused); }
        break;
      case rewindTen:
      case forwardTen:
        if (sessionActive && frame.duration > 0)
          Start(std::clamp<int64_t>(frame.position + (msg->what == rewindTen ? -10000 : 10000),
                                    0, frame.duration-1), paused, true);
        break;
      case seek:
        // A queued slider value belongs to the displayed track, not the
        // next one that happens to use the same controls.
        if (msg->GetInt64("playerCloseEpoch", -1) != closeEpoch ||
            msg->GetInt64("playerTrackEpoch", -1) != trackEpoch) break;
        if (sessionActive && frame.duration > 0) {
          auto value = std::clamp(msg->GetInt32("be:value", 0), int32(0), int32(1000));
          Start(std::min(frame.duration-1, frame.duration*value/1000), paused, true);
        }
        break;
      case PlayerSubtitles::Menu:
        if (sessionActive && frame.video) {
          BPoint point;
          uint32 buttons;
          GetMouse(&point, &buttons, false);
          subtitles.Show(this, ConvertToScreen(point), tracks[index].path);
        }
        break;
      case PlayerSubtitles::Choice:
      case PlayerSubtitles::File:
        if (sessionActive && frame.video) subtitles.Receive(this, *msg, tracks[index].path);
        break;
      case pictureToggle: showPicture = !showPicture; break;
      case mediaMode:
        if (inPanel) ReturnToDock();
        else if (!floating) EnterPanel();
        break;
      case miniPlayer:
        if (!fullScreen && sessionActive && frame.ready && !frame.video) {
          if (!floating) OpenFloating(false);
          miniPending = !miniPending; // Refresh applies the net toggle under its lock.
        }
        break;
      case detach:
        if (floating) ReturnFromWindow();
        else OpenFloating(false);
        break;
      case fullscreen:
        if (fullScreen) {
          if (returnToWindow) OpenFloating(false);
          else ReturnFromWindow();
        } else if (sessionActive && frame.video) {
          BScreen screen(floating ? floating : Window());
          if (!screen.IsValid()) break;
          returnToWindow = floating != nullptr;
          OpenFloating(true, screen.Frame());
        }
        break;
      case closePlayer: ResetPlayer(false, true); return;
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
        if (sessionActive) {
          frame = session.Poll();
          if (!frame.error.empty()) {
            const bool advance = frame.skip;
            Stop(frame.error);
            skip = advance && Adjacent(1) < tracks.size();
          }
        }
        {
          const bool failed = sessionActive && frame.failed;
          const bool ended = !failed && sessionActive && frame.ended;
          const auto *policy = MediaSessionPlugin();
          const auto action = policy ? policy->tick(failed, ended, paused, skip)
                                      : FolderPlayerTick(failed, ended, paused, skip);
          if (action == kListiMediaStop) Stop("File changed or could not be decoded");
          else if (action == kListiMediaAdvance) Advance();
        }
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
  PlayerSubtitles subtitles;
  FolderPlaybackSession session;
  FolderPlaybackSession::Frame frame;
  bool sessionActive = false;
  std::unique_ptr<BMessageRunner> timer;
  int64 closeEpoch = 0;
  int64 trackEpoch = 0;
  void BindClose(Controls* controls) {
    controls->image->epoch = ++closeEpoch;
    auto* bar = controls->bar;
    BControl* commands[] = {bar->close, bar->back, bar->pause, bar->forward, bar->slider,
                            bar->srt, bar->mode, bar->full, bar->attach, bar->mini};
    for (auto* command : commands)
      if (command) command->Message()->SetInt64("playerCloseEpoch", closeEpoch);
  }
  std::shared_ptr<const BBitmap> albumArt;
  bool compact = false;
  bool miniPending = false, closePending = false;
  bool fullScreen = false, returnToWindow = false;
  // Restore dimensions, not the old location: the user may have moved the mini.
  // Keep the same normal titled window so Stack & Tile can retain its identity.
  void SetCompact(bool value) {
    if (!floating || fullScreen || compact == value) return;
    if (value) windowFrame = floating->Frame();
    compact = value;
    floating->ResizeTo(value ? (albumArt ? 426 : 346) : windowFrame.Width(),
                       value ? 95 : windowFrame.Height());
    floating->MoveOnScreen();
    external->bar->mini->SetLabel(value ? "↗" : "▣");
    external->bar->mini->SetToolTip(value ? B_TRANSLATE("Expand player") : B_TRANSLATE("Mini player"));
  }
  BRect windowFrame{120, 120, 800, 520};
  BMessenger previousFocus;
  void RestoreFocus() {
    if (!Window()) return;
    if (previousFocus.IsValid()) {
      auto* view = dynamic_cast<BView*>(previousFocus.Target(nullptr));
      if (view && view->Window() == Window() && !view->IsHidden()) view->MakeFocus();
    }
    previousFocus = BMessenger();
    Window()->Activate();
  }
  BMessenger destination;
  bool inPanel = false, returnToPanel = false;
  PanelTools* Destination() const {
    return dynamic_cast<PanelTools*>(destination.Target(nullptr));
  }
  void EnterPanel() {
    auto* panel = Destination();
    if (!panel || !panel->CanShowMedia()) return;
    auto* controls = panel->Page(PanelPage::Media);
    if (!controls) controls = new Controls(this, false, false, true);
    BindClose(static_cast<Controls*>(controls));
    panel->ShowMedia(controls);
    dock->image->Present(nullptr);
    if (!IsHidden(this)) Hide();
    inPanel = true;
  }
  void LeavePanel() {
    if (!inPanel) return;
    inPanel = false;
    auto* panel = Destination();
    if (!panel) return;
    if (auto* controls = dynamic_cast<Controls*>(panel->Page(PanelPage::Media)))
      controls->image->Present(nullptr);
    if (panel->Current() == PanelPage::Media) panel->Select(PanelPage::Files);
  }
  void SyncPanel() {
    if (!inPanel) return;
    auto* panel = Destination();
    if (!panel || panel->IsHidden() || panel->Current() != PanelPage::Media)
      ReturnToDock();
  }
  void ReturnFromWindow() {
    ReturnToDock();
    if (returnToPanel) EnterPanel();
    returnToPanel = false;
  }
  void ReturnToDock() {
    LeavePanel();
    CloseFloating();
    BindClose(dock);
    if (IsHidden(this)) Show();
    RestoreFocus();
  }
  void OpenFloating(bool screen, BRect bounds = BRect()) {
    if (!floating) {
      returnToPanel = inPanel;
      LeavePanel();
      dock->image->Present(nullptr);
    }
    if (!floating && Window() && Window()->CurrentFocus())
      previousFocus = BMessenger(Window()->CurrentFocus());
    CloseFloating();
    fullScreen = screen;
    external = new Controls(this, true, screen);
    BindClose(external);
    floating = new Floating(BMessenger(this), screen, screen ? bounds : windowFrame, closeEpoch);
    BLayoutBuilder::Group<> layout(floating, B_HORIZONTAL, 4);
    if (!screen && albumArt) {
      auto* cover = new CoverView("mini cover", 76);
      cover->SetCover(albumArt.get());
      layout.Add(cover,0);
    }
    if (!screen) external->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNLIMITED));
    layout.Add(external);
    if (!IsHidden(this)) Hide();
    floating->Show();
  }
  bool CloseFloating(bool deferBusy = false) {
    if (floating && deferBusy && floating->LockWithTimeout(0) != B_OK) return false;
    if (floating && (deferBusy || floating->Lock())) {
      if (!fullScreen && !compact) windowFrame = floating->Frame();
      floating->Quit();
    }
    miniPending = false;
    compact = false;
    fullScreen = false;
    floating = nullptr;
    external = nullptr;
    return true;
  }
  void Stop(std::string message) {
    miniPending = false;
    session.Stop();
    sessionActive = false;
    frame = {};
    paused = skip = false;
    status = message;
  }
  void Start(int64_t position = 0, bool keepPaused = false, bool seeking = false) {
    if (!seeking) {
      ++trackEpoch;
      subtitles.Reset();
    }
    if (!embeddedPlaybackEnabled) { Close(); return; }
    Stop("No visible media files");
    if (tracks.empty()) return;
    try {
      session.Start(tracks[index], position, keepPaused);
      sessionActive = true;
      paused = keepPaused;
      status.clear();
    } catch (const AudioOutputError& e) {
      Stop(e.what());
    } catch (const std::exception&) {
      Stop("Cannot play this file");
      skip = Adjacent(1) < tracks.size();
    }
  }
  size_t Adjacent(int direction) const {
    const auto *media = MediaPlugin();
    return media ? media->queueStep(index, tracks.size(), direction, nullptr, nullptr) : tracks.size();
  }
  void Advance() {
    const auto forward = Adjacent(1);
    if (forward < tracks.size()) { index = forward; Start(); }
    else {
      // The same button now means Replay. A late Pause must not restart it.
      ++trackEpoch;
      Stop("Finished");
    }
  }
  void Refresh() {
    if (!dock) return;
    // A refresh is disposable. Never hold the main window waiting for
    // another looper to draw; the next tick presents the latest frame.
    auto* target = floating ? static_cast<BLooper*>(floating) : Looper();
    if (!target || target->LockWithTimeout(0) != B_OK) return;
    struct Unlock {
      BLooper* target;
      ~Unlock() { target->Unlock(); }
    } unlock{target};
    if (miniPending) {
      miniPending = false;
      if (floating && !fullScreen && sessionActive && frame.ready && !frame.video)
        SetCompact(!compact);
    }
    SyncPanel();
    auto* panel = Destination();
    auto* controls = floating ? external : inPanel
      ? static_cast<Controls*>(panel->Page(PanelPage::Media)) : dock;
    auto* bar = controls->bar;
    if (controls == dock) bar->mode->SetEnabled(panel && panel->CanShowMedia());
    const bool hasVideo = sessionActive && frame.video;
    if (hasVideo && compact) SetCompact(false);
    const bool showMini = sessionActive && frame.ready && !hasVideo && !fullScreen;
    if (bar->mini && showMini == bar->mini->IsHidden(bar->mini)) {
      if (showMini) bar->mini->Show(); else bar->mini->Hide();
    }
    bar->canRestore = hasVideo && !showPicture && !fullScreen;
    if (hasVideo == bar->srt->IsHidden(bar->srt)) {
      if (hasVideo) bar->srt->Show(); else bar->srt->Hide();
    }
    bar->srt->SetLabel(subtitles.Enabled() ? B_TRANSLATE("SRT ✓") : B_TRANSLATE("SRT"));
    bar->full->SetEnabled(hasVideo || fullScreen);
    const bool visible = fullScreen || (hasVideo && showPicture);
    if (visible == controls->image->IsHidden(controls->image)) {
      if (visible) controls->image->Show(); else controls->image->Hide();
    }
    const auto position = sessionActive ? frame.position : 0;
    controls->image->Present(visible && sessionActive ? frame.picture : nullptr, subtitles.Text(position));
    auto name = tracks.empty() ? "" : DisplayPathBytes(tracks[index].title);
    if (hasVideo && subtitles.Failed()) bar->title->Update(B_TRANSLATE("Cannot load SRT"));
    else bar->title->Update(status.empty() ? name : status + (name.empty() ? "" : ": " + name));
    // Physical release can precede MouseUp and its Invoke(). Keep the
    // old track identity until the control has finished the gesture.
    if (!bar->pause->IsTracking()) {
      auto* request = bar->pause->Message();
      if (request->GetInt64("playerTrackEpoch", -1) != trackEpoch)
        request->SetInt64("playerTrackEpoch", trackEpoch);
    }
    if (bar->pause->playing != bool(sessionActive && frame.ready && !paused)) {
      bar->pause->playing = sessionActive && frame.ready && !paused;
      bar->pause->SetToolTip(bar->pause->playing ? B_TRANSLATE("Pause") : B_TRANSLATE("Play"));
      bar->pause->Invalidate();
    }
    bar->pause->SetEnabled(!tracks.empty() && (!sessionActive || frame.ready));
    bar->back->SetEnabled(Adjacent(-1) < tracks.size());
    bar->forward->SetEnabled(Adjacent(1) < tracks.size());
    const auto duration = sessionActive ? frame.duration : 0;
    bar->elapsed->SetText(SpokenTime(position/1000*1000).c_str());
    bar->total->SetText(SpokenTime(duration/1000*1000).c_str());
    bar->slider->SetEnabled(duration > 0);
    BPoint pointer;
    uint32 buttons = 0;
    bar->slider->GetMouse(&pointer, &buttons, false);
    if (!buttons && !bar->slider->IsTracking()) {
      auto* request = bar->slider->Message();
      if (request->GetInt64("playerTrackEpoch", -1) != trackEpoch)
        request->SetInt64("playerTrackEpoch", trackEpoch);
      bar->slider->SetValue(duration > 0 ? 1000 * position / duration : 0);
    }
  }
};
}
bool PlaybackAvailable() { return embeddedPlaybackEnabled && MediaPlugin(); }
bool IsPlaybackName(const std::string& path) {
  if (IsMusicFilename(path) || IsExtendedAudioFilename(path)) return true;
  const auto dot = path.rfind('.');
  if (dot == path.npos) return false;
  auto ext = path.substr(dot+1);
  for (char& c : ext) if (c >= 'A' && c <= 'Z') c += 'a'-'A';
  return Inspector::IsVideoExtension(ext);
}
BGroupView* CreateFolderPlayer() { return new Player; }
bool CurrentFolderTrack(BGroupView* player, SpokenPart& result) {
  return player && static_cast<Player*>(player)->CurrentTrack(result);
}
void StopFolderPlayback(BGroupView* player) { static_cast<Player*>(player)->Close(); }
void PlayAlbumTracks(BGroupView* player, std::vector<SpokenPart> tracks, size_t index,
                     std::shared_ptr<const BBitmap> artwork) {
  if (MediaPlugin()) static_cast<Player*>(player)->PlayQueue(std::move(tracks), index, nullptr,
                                                            std::move(artwork));
}
void PlayTracks(BGroupView* player, std::vector<SpokenPart> tracks, size_t index, PanelTools* opposite) {
  if (MediaPlugin()) static_cast<Player*>(player)->PlayQueue(std::move(tracks), index, opposite);
}
void PlayFolder(BGroupView* player, const std::string& folder, const std::vector<PaneEntry*>& rows,
                const std::string& selected, PanelTools* opposite) {
  if (MediaPlugin()) static_cast<Player*>(player)->Play(folder, rows, selected, opposite);
}
}
