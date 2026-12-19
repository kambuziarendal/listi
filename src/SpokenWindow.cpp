// SPDX-License-Identifier: MIT
#include "PluginLoader.h"
#include "PlaybackPolicy.h"
#include "SpokenWindow.h"
#include "SpokenLibrary.h"
#include "SpokenPlayback.h"
#include "AdaptiveScrollView.h"
#include "ApplicationServices.h"
#include "DisplayPathBytes.h"
#include <Button.h>
#include <LayoutBuilder.h>
#include <ListView.h>
#include <MessageRunner.h>
#include <Messenger.h>
#include <Screen.h>
#include <StringItem.h>
#include <StringView.h>
#include <TextControl.h>
#include <Window.h>
#include <algorithm>
#include <filesystem>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <Catalog.h>

#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "SpokenWindow"


namespace Listi {
namespace {
constexpr uint32 kLoaded = 'spld', kGroup = 'spgr', kPart = 'sppt', kSave = 'spsv',
  kPlay = 'sppy', kPause = 'spps', kToggle = 'sptg', kReset = 'sprs', kTick = 'sptk';

struct Scan {
  std::atomic<bool> cancelled{false};
  std::mutex lock;
  SpokenLibrary library;
  ListeningMarks marks;
  std::string error;
};

// Rebind paths in the read snapshot only. Save keeps the original row's key
// and revision so concurrent windows still go through the same SQLite CAS.
void ResolveAudiobookMarks(SpokenLibrary& library, ListeningMarks& marks) {
  std::map<std::string, std::string> paths;
  for (const auto& group : library.groups) {
    for (const auto& part : group.parts) {
      auto entry = paths.emplace(part.stamp, part.path);
      if (!entry.second && entry.first->second != part.path)
        entry.first->second.clear(); // Ambiguous hard links, not chapters.
    }
  }
  std::map<std::string, std::string> legacy;
  for (auto& entry : marks) {
    auto& mark = entry.second;
    if (entry.first.compare(0, 5, "book:") == 0) {
      auto inserted = legacy.emplace(mark.stamp, entry.first);
      if (!inserted.second) inserted.first->second.clear();
    } else if (entry.first.compare(0, 10, "book-node:") != 0) {
      continue;
    }
    const auto path = paths.find(mark.stamp);
    if (path != paths.end() && !path->second.empty()) mark.path = path->second;
  }
  for (auto& group : library.groups) {
    if (marks.count(group.key)) continue;
    std::string latest;
    for (const auto& part : group.parts) {
      const auto old = legacy.find(part.stamp);
      if (old == legacy.end() || old->second.empty()) continue;
      const auto& mark = marks.at(old->second);
      if (mark.path == part.path && (latest.empty() || mark.revision > marks.at(latest).revision))
        latest = old->second;
    }
    if (!latest.empty()) group.key = latest;
  }
}

std::string Safe(const std::string& text) {
  return DisplayPathBytes(text);
}
const char* BookState(ListeningStatus state) {
  switch (state) {
    case ListeningStatus::InProgress: return "In progress";
    case ListeningStatus::Finished: return "Finished";
    default: return "Not started";
  }
}

void Clear(BListView* list) {
  while (list->CountItems()) delete list->RemoveItem(list->CountItems()-1);
}
void SetRow(BListView* rows, int32 index, const std::string& label) {
  if (auto* item = dynamic_cast<BStringItem*>(rows->ItemAt(index))) {
    item->SetText(label.c_str());
    item->Update(rows, be_plain_font);
    rows->InvalidateItem(index);
  }
}
class SpokenWindow final : public BWindow {
  const std::filesystem::path root;
  const bool podcasts;
  const std::string settings;
  std::shared_ptr<Scan> scan;
  SpokenLibrary library;
  ListeningMarks marks;
  BListView *groups, *parts;
  BTextControl* timeField;
  BStringView *summary, *status;
  BButton *play, *pause, *save, *toggle, *reset;
  int32 groupIndex = -1, partIndex = -1;
  std::unique_ptr<SpokenPlayback> playback;
  std::unique_ptr<BMessageRunner> timer;
  bigtime_t lastCheckpoint = 0;
  bool showingPreroll = false;

  void Status(const std::string& message) {
    status->SetText(message.c_str());
    status->SetToolTip(message.c_str());
  }
  const SpokenGroup& Group() const { return library.groups.at(groupIndex); }
  const SpokenPart& Part() const { return Group().parts.at(partIndex); }
  ListeningMark Mark(const std::string& key) const {
    auto it = marks.find(key);
    return it == marks.end() ? ListeningMark{} : it->second;
  }
  bool Played(const SpokenPart& part) const {
    auto mark = Mark(EpisodeKey(part));
    return mark.stamp == part.stamp && mark.status == ListeningStatus::Finished;
  }
  bool SavedPartPresent(const SpokenGroup& group, const ListeningMark& mark) const {
    auto found = SpokenPartAt(group, mark.path, mark.ms);
    return found < group.parts.size() && group.parts[found].stamp == mark.stamp;
  }
  std::string GroupLabel(const SpokenGroup& group) const {
    if (podcasts) return Safe(group.title);
    std::string author = group.creator.empty() ? "Unknown author" : Safe(group.creator);
    if (group.creator.empty()) {
      const auto dir = std::filesystem::path(group.parts.front().path).parent_path();
      auto location = dir.lexically_relative(root);
      if (location.empty() || location == ".") location = dir.filename();
      author += " (" + Safe(location.string()) + ")";
    }
    const auto mark = Mark(group.key);
    std::string state = BookState(mark.status);
    if (!mark.path.empty() && !SavedPartPresent(group, mark)) state = "Saved part unavailable";
    return state + "  /  " + Safe(group.title) + "  /  " + author;
  }
  std::string PartLabel(const SpokenPart& part) const {
    if (podcasts)
      return std::string(Played(part) ? "Played" : "Unplayed") + "  /  " +
             (part.date.empty() ? "Undated" : Safe(part.date)) + "  /  " + Safe(part.title);
    std::string number;
    if (part.disc > 0) number += std::to_string(part.disc) + ".";
    if (part.track > 0) number += std::to_string(part.track) + ". ";
    return number + Safe(part.title) + "  /  " + SpokenTime(part.startMs);
  }
  void Controls() {
    const bool selected = partIndex >= 0;
    play->SetEnabled(embeddedPlaybackEnabled && selected && !playback);
    pause->SetEnabled(bool(playback));
    save->SetEnabled(selected && !playback);
    toggle->SetEnabled(selected && !playback);
    reset->SetEnabled(selected && !playback);
    timeField->SetEnabled(selected && !playback);
    if (selected && podcasts) toggle->SetLabel(Played(Part()) ? "Mark unplayed" : "Mark played");
  }
  void Save(ListeningStatus state, int64_t ms) {
    const auto& part = Part();
    if (!SameSpokenFile(part)) throw std::runtime_error("The file changed. Reopen this view before saving.");
    const auto key = podcasts ? EpisodeKey(part) : Group().key;
    auto mark = Mark(key);
    mark.path = part.path; mark.stamp = part.stamp; mark.ms = ms; mark.status = state;
    SaveListeningMark(settings, key, mark);
    marks[key] = mark;
    SetRow(groups, groupIndex, GroupLabel(Group()));
    SetRow(parts, partIndex, PartLabel(part));
  }
  void Present(int64_t ms) {
    const auto& part = Part();
    const auto author = !podcasts && !Group().creator.empty() ? "  /  " + Safe(Group().creator) : "";
    const std::string label = Safe(Group().title) + author + "  /  " + Safe(part.title) +
                              "  /  " + Safe(std::filesystem::path(part.path).filename());
    summary->SetText(label.c_str());
    summary->SetToolTip((label + "\n" + Safe(part.path)).c_str());
    timeField->SetText(SpokenTime(ms).c_str());
    Controls();
  }
  int64_t EnteredTime(bool playing) const {
    auto ms = ParseSpokenTime(timeField->Text());
    if (ms < Part().startMs || (Part().endMs > 0 &&
        (playing ? ms >= Part().endMs : ms > Part().endMs)))
      throw std::runtime_error("Enter a time within the selected part or chapter.");
    return ms;
  }
  void Start(int64_t ms) {
    if (!embeddedPlaybackEnabled) return;
    const auto& parts = Group().parts;
    size_t last = partIndex;
    while (last+1 < parts.size() && parts[last+1].path == Part().path) ++last;
    auto player = std::make_unique<SpokenPlayback>(Part(), ms, parts[last].endMs);
    if (!podcasts) Save(ListeningStatus::InProgress, ms);
    playback = std::move(player);
    lastCheckpoint = system_time();
    Controls();
    showingPreroll = playback->Preparing();
    if (showingPreroll) Status("Finding the saved position… Use Pause to stop.");
    else PlayingStatus();
  }
  void PlayingStatus() {
    Status(podcasts ? "Playing. The episode is marked played at the end." :
                       "Playing. Bookmarks update while listening and on pause.");
  }
  void LocatePlayback(int64_t ms) {
    const auto i = SpokenPartAt(Group(), Part().path, ms);
    if (i < Group().parts.size() && i != static_cast<size_t>(partIndex)) {
      partIndex = static_cast<int32>(i);
      parts->Select(partIndex);
      parts->ScrollToSelection();
      Present(ms);
    } else if (ParseSpokenTime(timeField->Text()) != ms)
      timeField->SetText(SpokenTime(ms).c_str());
  }
  void Stop(bool store) {
    if (!playback) return;
    const auto pos = playback->PositionMs();
    playback.reset();
    LocatePlayback(pos);
    Controls();
    if (store && !podcasts) Save(ListeningStatus::InProgress, pos);
  }
  void Tick() {
    if (!embeddedPlaybackEnabled && playback) {
      Stop(true);
      Status("Built-in playback is disabled.");
    }
    play->SetEnabled(embeddedPlaybackEnabled && partIndex >= 0 && !playback);
    if (!playback || playback->Preparing()) return;
    if (playback->Failed()) {
      Stop(true);
      Status("Playback stopped: the decoder could not continue.");
      return;
    }
    if (showingPreroll) { showingPreroll = false; PlayingStatus(); }
    const auto ms = playback->PositionMs();
    LocatePlayback(ms);
    if (playback->Ended()) {
      playback.reset();
      Controls();
      if (podcasts) {
        Save(ListeningStatus::Finished, 0);
        Controls(); Status("Playback ended. Episode marked played.");
        return;
      }
      // Do not mark the audiobook finished if the decoder unexpectedly stopped
      // short of this file's known duration.
      const auto& group = Group();
      const auto *media = MediaPlugin();
      if (!media) return;
      const auto sameFile = [](void *context, size_t row) -> int {
        const auto &window = *static_cast<SpokenWindow *>(context);
        return window.Group().parts[row].path == window.Part().path;
      };
      const size_t next = media->queueStep(static_cast<size_t>(partIndex), group.parts.size(),
                                           1, this, sameFile);
      auto duration = group.parts[next-1].endMs;
      if (duration > 0 && ms+2000 < duration) {
        Save(ListeningStatus::InProgress, ms);
        Status("Playback stopped before the end. Position saved.");
      } else if (next < group.parts.size()) {
        Save(ListeningStatus::InProgress, ms);
        partIndex = static_cast<int32>(next);
        parts->Select(partIndex); parts->ScrollToSelection();
        Present(Part().startMs);
        Start(Part().startMs);
      } else {
        Save(ListeningStatus::Finished, duration > 0 ? duration : ms);
        Status("End of audiobook. Marked finished.");
      }
      return;
    }
    if (!podcasts && system_time()-lastCheckpoint >= 15000000) {
      Save(ListeningStatus::InProgress, ms);
      lastCheckpoint = system_time();
    }
  }
  void SelectPart(int32 index) {
    if (index == partIndex || index < 0 || index >= static_cast<int32>(Group().parts.size())) return;
    Stop(true);
    partIndex = index; parts->Select(index);
    const auto& part = Part();
    int64_t ms = part.startMs;
    const auto mark = Mark(Group().key);
    if (!podcasts && mark.path == part.path && mark.stamp == part.stamp &&
        SpokenPartAt(Group(),part.path,mark.ms) == static_cast<size_t>(index))
      ms = mark.ms;
    Present(ms);
    Status(podcasts ? PartLabel(part) : std::string(BookState(mark.status)) + "  /  " + Safe(part.path));
  }
  void SelectGroup(int32 index) {
    if (index == groupIndex || index < 0 || index >= static_cast<int32>(library.groups.size())) return;
    Stop(true);
    groupIndex = index; partIndex = -1;
    Clear(parts);
    const auto& group = Group();
    for (const auto& part : group.parts) parts->AddItem(new BStringItem(PartLabel(part).c_str()));
    size_t selected = 0;
    bool unavailable = false;
    if (!podcasts) {
      auto mark = Mark(group.key);
      if (!mark.path.empty()) {
        auto found = SpokenPartAt(group, mark.path, mark.ms);
        if (found < group.parts.size() && group.parts[found].stamp == mark.stamp) selected = found;
        else unavailable = true;
      }
    } else {
      const auto it = std::find_if(group.parts.begin(), group.parts.end(),
                                   [&](const auto& p){return !Played(p);});
      if (it != group.parts.end()) selected = it - group.parts.begin();
    }
    parts->Select(selected); parts->ScrollToSelection();
    SelectPart(selected);
    if (unavailable) Status("The bookmarked file changed or is no longer here. Select a new position.");
  }
  void Loaded() {
    auto result = std::move(scan);
    std::lock_guard<std::mutex> guard(result->lock);
    if (!result->error.empty()) { Status(result->error); return; }
    library = std::move(result->library); marks = std::move(result->marks);
    int64_t newest = 0;
    int32 selected = 0;
    for (size_t i = 0; i < library.groups.size(); ++i) {
      const auto& group = library.groups[i];
      groups->AddItem(new BStringItem(GroupLabel(group).c_str()));
      if (!podcasts) {
        auto revision = Mark(group.key).revision;
        if (revision > newest) { newest = revision; selected = static_cast<int32>(i); }
      }
    }
    if (library.groups.empty()) {
      Status("No readable local audio found. Skipped: " + std::to_string(library.skipped) + ".");
      return;
    }
    groups->Select(selected); groups->ScrollToSelection();
    SelectGroup(selected);
    if (library.skipped) Status(std::string(status->Text()) + "  /  Skipped: " + std::to_string(library.skipped));
  }
public:
  SpokenWindow(std::string folder, bool mode)
      : BWindow(BRect(0,0,845,440), mode ? "Listi: Podcasts" : "Listi: Audiobooks",
                B_TITLED_WINDOW, B_AUTO_UPDATE_SIZE_LIMITS | B_CLOSE_ON_ESCAPE),
        root(folder), podcasts(mode), settings(SettingsPath("Listi_listening.sqlite3").String()) {
    groups = new BListView("spoken groups");
    parts = new BListView("spoken parts");
    groups->SetSelectionMessage(new BMessage(kGroup));
    parts->SetSelectionMessage(new BMessage(kPart));
    auto* groupScroll = new AdaptiveScrollView("spoken library scroll", groups, true);
    auto* partScroll = new AdaptiveScrollView("spoken parts scroll", parts, true);
    groupScroll->SetExplicitMinSize(BSize(210,120));
    partScroll->SetExplicitMinSize(BSize(255,120));
    timeField = new BTextControl("spoken time", B_TRANSLATE("Time in file:"), "0:00:00", nullptr);
    timeField->SetToolTip(B_TRANSLATE("Absolute file time. Enter seconds, m:ss or h:mm:ss."));
    play = new BButton("spoken play", B_TRANSLATE("Play from time"), new BMessage(kPlay));
    pause = new BButton("spoken pause", mode ? "Pause" : "Pause and save", new BMessage(kPause));
    save = new BButton("spoken save", B_TRANSLATE("Save bookmark"), new BMessage(kSave));
    toggle = new BButton("spoken toggle", mode ? "Mark played" : "Mark finished", new BMessage(kToggle));
    reset = new BButton("spoken reset", B_TRANSLATE("Reset to not started"), new BMessage(kReset));
    summary = new BStringView("spoken selection", "");
    status = new BStringView("spoken status", B_TRANSLATE("Reading local audio…"));
    summary->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED,B_SIZE_UNSET));
    status->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED,B_SIZE_UNSET));
    summary->SetExplicitMinSize(BSize(1,B_SIZE_UNSET));
    status->SetExplicitMinSize(BSize(1,B_SIZE_UNSET));
    BLayoutBuilder::Group<>(this, B_VERTICAL).SetInsets(B_USE_WINDOW_INSETS)
      .AddGroup(B_HORIZONTAL)
        .AddGroup(B_VERTICAL).Add(new BStringView(nullptr, mode ? "Shows" : "Audiobooks and authors")).Add(groupScroll).End()
        .AddGroup(B_VERTICAL).Add(new BStringView(nullptr, mode ? "Episodes (newest first)" : "Parts and chapters")).Add(partScroll).End()
      .End()
      .Add(summary)
      .AddGroup(B_HORIZONTAL).Add(timeField).Add(play).Add(pause).End()
      .AddGroup(B_HORIZONTAL).Add(save).Add(toggle).Add(reset).AddGlue().End()
      .Add(status);
    if (mode) { save->Hide(); reset->Hide(); }
    groups->SetTarget(this); parts->SetTarget(this);
    Controls();
    GetLayout()->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNLIMITED));
    const auto screen = BScreen(this).Frame();
    ResizeTo(std::min(845.f, screen.Width() - 32), std::min(440.f, screen.Height() - 56));
    CenterOnScreen();
    BMessage pulse(kTick);
    timer = std::make_unique<BMessageRunner>(BMessenger(this), &pulse, 500000);
    if (timer->InitCheck() != B_OK) throw std::runtime_error("Cannot monitor audio playback.");
    scan = std::make_shared<Scan>();
    std::thread([folder = std::move(folder), mode, file = settings, result = scan, target = BMessenger(this)] {
      {
        std::lock_guard<std::mutex> guard(result->lock);
        try {
          result->library = ReadSpokenLibrary(folder, mode, result->cancelled);
          if (!result->cancelled) {
            result->marks = LoadListeningMarks(file);
            if (!mode) ResolveAudiobookMarks(result->library, result->marks);
          }
        } catch (const std::exception& e) { result->error = e.what(); }
      }
      if (!result->cancelled) target.SendMessage(kLoaded);
    }).detach();
  }
  ~SpokenWindow() override { if (scan) scan->cancelled = true; }
  bool QuitRequested() override {
    try { Stop(true); return true; }
    catch (const std::exception& e) { Status(e.what()); return false; }
  }
  void MessageReceived(BMessage* msg) override {
    try {
      switch (msg->what) {
        case kLoaded: Loaded(); break;
        case kGroup: SelectGroup(groups->CurrentSelection()); break;
        case kPart: if (groupIndex >= 0) SelectPart(parts->CurrentSelection()); break;
        case kTick: Tick(); break;
        case kPlay: if (embeddedPlaybackEnabled && !playback && partIndex >= 0) Start(EnteredTime(true)); break;
        case kPause:
          if (playback) { Stop(true); Status(podcasts ? "Paused." : "Paused. Bookmark saved."); }
          break;
        case kSave:
          if (!podcasts && partIndex >= 0 && !playback) {
            Save(ListeningStatus::InProgress, EnteredTime(false)); Status("Bookmark saved.");
          }
          break;
        case kToggle:
          if (partIndex >= 0 && !playback) {
            auto state = podcasts && Played(Part()) ? ListeningStatus::NotStarted : ListeningStatus::Finished;
            Save(state, podcasts ? 0 : EnteredTime(false)); Controls();
            Status(podcasts ? PartLabel(Part()) : "Audiobook marked finished.");
          }
          break;
        case kReset:
          if (!podcasts && partIndex >= 0 && !playback) {
            partIndex = 0; parts->Select(0); parts->ScrollToSelection();
            Save(ListeningStatus::NotStarted, Part().startMs);
            Present(Part().startMs); Status("Audiobook reset to not started.");
          }
          break;
        default: BWindow::MessageReceived(msg); break;
      }
    } catch (const std::exception& e) {
      playback.reset(); Controls(); Status(e.what());
    }
  }
};
}
void OpenSpokenWindow(std::string folder, bool podcasts) {
  if (!MediaPlugin()) return;
  (new SpokenWindow(std::move(folder), podcasts))->Show();
}
}
