// SPDX-License-Identifier: MIT
#include "MusicRecognitionWindow.h"
#include "MusicAttributeWindow.h"
#include "Common.h"
#include "MusicRecognitionReply.h"
#include <Application.h>
#include <Button.h>
#include <Entry.h>
#include <LayoutBuilder.h>
#include <ListView.h>
#include <Path.h>
#include <Roster.h>
#include <ScrollView.h>
#include <StringItem.h>
#include <StringView.h>
#include <TextControl.h>
#include <TextView.h>
#include <Window.h>
#include <algorithm>
#include <filesystem>
#include <mutex>
#include <set>
#include <stdexcept>
#include <thread>
#include <unistd.h>

namespace Listi {
namespace {
enum : uint32 {
  kLookup = 'mrgo', kFinished = 'mrdn', kRelease = 'mrrl', kTrack = 'mrtr',
  kRecording = 'mrrc', kApply = 'mrus', kSaved = 'mrsv', kWriteAccepted = 'mrwa'
};

std::mutex keyLock;
std::string sessionClient, sessionUser; // Never saved to settings or the media.

std::string HelperPath() {
  app_info info;
  BPath path;
  if (!be_app || be_app->GetAppInfo(&info) != B_OK || BEntry(&info.ref, true).GetPath(&path) != B_OK)
    throw std::runtime_error("Could not locate Listi's installed music helper.");
  const auto directory = std::filesystem::path(path.Path()).parent_path();
  const auto installed = directory.parent_path() / "lib/listi/listi-music-lookup.py";
  if (access(installed.c_str(), R_OK) == 0)
    return installed;
  if (directory.filename().string().rfind("objects.", 0) == 0 && directory.parent_path().filename() == "src")
    return directory.parent_path().parent_path() / "tools/listi-music-lookup.py";
  return installed;
}

struct Lookup {
  std::atomic<bool> cancelled{false};
  std::mutex lock;
  std::unique_ptr<MusicResults> results;
  std::string error;

  void Run(BMessenger target, std::vector<std::string> paths, std::string client, std::string user) {
    try {
      auto sources = ExpandMusicSelection(paths, [&] { return cancelled.load(); });
      const auto request = MusicRequest(sources, client, user);
      const auto reply = RunMusicLookup("/boot/system/bin/python3", HelperPath(), request, cancelled);
      auto ready = std::make_unique<MusicResults>(ReadMusicReply(std::move(sources), reply));
      std::lock_guard<std::mutex> guard(lock);
      results = std::move(ready);
    } catch (const std::exception& problem) {
      std::string message = problem.what();
      // Only display helper diagnostics that do not echo a supplied credential.
      if (message.find(client) != std::string::npos ||
          (!user.empty() && message.find(user) != std::string::npos))
        message = "Music recognition failed. Check the keys and try again.";
      std::lock_guard<std::mutex> guard(lock);
      error = std::move(message);
    }
    if (!cancelled) target.SendMessage(kFinished);
  }
};

std::string Caption(const MusicTags& tags) {
  std::string text = tags.track ? std::to_string(tags.track) + ". " : "";
  if (!tags.artist.empty()) text += tags.artist + " · ";
  return text + tags.title;
}

void Empty(BListView* list) {
  while (list->CountItems())
    delete list->RemoveItem(list->CountItems() - 1);
}

BTextControl* KeyField(const char* name, const char* label) {
  auto* field = new BTextControl(name, label, "", nullptr);
  field->TextView()->HideTyping(true);
  field->TextView()->SetDoesUndo(false);
  field->TextView()->SetMaxBytes(512);
  return field;
}

BScrollView* ListBox(BListView*& list, const char* name, uint32 action) {
  list = new BListView(name);
  list->SetSelectionMessage(new BMessage(action));
  auto* scroll = new BScrollView((std::string(name) + " scroll").c_str(), list, 0, true, true);
  scroll->SetExplicitMinSize(BSize(180, 62));
  return scroll;
}

class RecognitionWindow final : public BWindow {
public:
  RecognitionWindow(BMessenger owner, std::vector<std::string> paths)
      : BWindow(BRect(70, 65, 805, 605), "Listi: Recognize music", B_TITLED_WINDOW,
                B_AUTO_UPDATE_SIZE_LIMITS),
        owner(owner), paths(std::move(paths)) {
    client = KeyField("client key", "AcoustID application key:");
    user = KeyField("user key", "User key (optional):");
    {
      std::lock_guard<std::mutex> guard(keyLock);
      client->SetText(sessionClient.c_str());
      user->SetText(sessionUser.c_str());
    }
    status = new BStringView("recognition status", "");
    status->SetExplicitMinSize(BSize(100, B_SIZE_UNSET));
    lookup = new BButton("recognize", "Look up", new BMessage(kLookup));
    apply = new BButton("apply", "Use selection", new BMessage(kApply));
    cancel = new BButton("cancel", "Cancel", new BMessage(B_QUIT_REQUESTED));
    auto* editions = ListBox(releaseList, "release list", kRelease);
    auto* files = ListBox(trackList, "track list", kTrack);
    auto* recordings = ListBox(recordingList, "recording list", kRecording);
    const std::string target = this->paths.size() == 1 ? this->paths.front() :
                               std::to_string(this->paths.size()) + " selected files";
    auto* targetView = new BStringView("recognition target", target.c_str());
    targetView->SetExplicitMinSize(BSize(100, B_SIZE_UNSET));
    targetView->SetToolTip(target.c_str());
    auto layout = BLayoutBuilder::Group<>(this, B_VERTICAL, B_USE_DEFAULT_SPACING);
    layout
        .SetInsets(B_USE_WINDOW_INSETS)
        .Add(targetView)
        .Add(new BStringView(nullptr, "Look up fingerprints with AcoustID and release details with MusicBrainz."))
        .Add(client).Add(user)
        .AddGroup(B_HORIZONTAL).Add(new BStringView(nullptr, "Keys are kept only until Listi quits."))
          .AddGlue().Add(lookup).End()
        .Add(new BStringView(nullptr, "Release")).Add(editions)
        .AddGroup(B_HORIZONTAL)
          .AddGroup(B_VERTICAL).Add(new BStringView(nullptr, "Selected files")).Add(files).End()
          .AddGroup(B_VERTICAL).Add(new BStringView(nullptr, "Recording choices")).Add(recordings).End()
        .End()
        .Add(status);
    // Keep writing to Tracker independent of new search results and their
    // Listi-only Use selection button. Only a previously accepted file qualifies.
    auto buttons = layout.AddGroup(B_HORIZONTAL);
    if (this->paths.size() == 1 && IsMusicFilename(target)) {
      struct stat file;
      if (lstat(target.c_str(), &file) == 0 && S_ISREG(file.st_mode)) {
        const auto accepted = RecognizedMusicTags(target, file);
        if (!accepted.artist.empty() || !accepted.album.empty() || !accepted.title.empty() ||
            accepted.track > 0) {
          writeAccepted = new BButton("accepted attributes", "Write accepted fields…",
                                      new BMessage(kWriteAccepted));
          buttons.Add(writeAccepted);
        }
      }
    }
    buttons.AddGlue().Add(cancel).Add(apply);
    for (auto* list : {releaseList, trackList, recordingList})
      list->SetTarget(this);
    apply->SetEnabled(false);
    if (writeAccepted)
      Status("A private match is saved. You can write accepted fields without looking it up again.");
    else
      Status(client->Text()[0] ? "Ready to look up the selection." :
             "Enter your own AcoustID application key to look up music.");
    CenterOnScreen();
  }

  ~RecognitionWindow() override {
    if (attempt) attempt->cancelled = true;
    for (auto* list : {releaseList, trackList, recordingList}) {
      list->SetSelectionMessage(nullptr);
      Empty(list);
    }
  }

  bool QuitRequested() override {
    return !saving; // Once Use selection is pressed, let the atomic local save finish.
  }

  void MessageReceived(BMessage* message) override {
    switch (message->what) {
      case kLookup: StartLookup(); break;
      case kFinished: FinishLookup(); break;
      case kRelease: ShowMode(); break;
      case kTrack: ShowRecordings(); break;
      case kRecording:
        if (RememberRecording()) ShowChoices();
        break;
      case kApply: Apply(); break;
      case kWriteAccepted:
        if (writeAccepted && writeAccepted->IsEnabled() && !attempt && !saving) {
          try { OpenMusicAttributeWindow(*this, owner, paths.front()); }
          catch (const std::exception& problem) { Status(problem.what()); }
        }
        break;
      case kSaved:
        saving = false;
        if (message->HasString("error")) {
          Status(message->GetString("error", "Could not save the selection."));
          // Never offer an outdated result for a second blind Apply.
          ResetResults();
          lookup->SetEnabled(true);
          cancel->SetEnabled(true);
          client->SetEnabled(true);
          user->SetEnabled(true);
        } else PostMessage(B_QUIT_REQUESTED);
        break;
      default: BWindow::MessageReceived(message);
    }
  }

private:
  void Status(const std::string& text) {
    status->SetText(text.c_str());
    status->SetToolTip(text.c_str());
  }

  void ResetResults() {
    result.reset();
    Empty(releaseList);
    Empty(trackList);
    Empty(recordingList);
    chosen.clear();
    recordingTrack = -1;
    apply->SetEnabled(false);
  }

  void StartLookup() {
    if (attempt || saving) return;
    std::string id = client->Text(), token = user->Text();
    if (id.find_first_not_of(" \t\r\n") == std::string::npos) {
      Status("Enter your own AcoustID application key first.");
      client->MakeFocus(true);
      return;
    }
    {
      std::lock_guard<std::mutex> guard(keyLock);
      sessionClient = id;
      sessionUser = token;
    }
    ResetResults();
    if (writeAccepted) writeAccepted->SetEnabled(false);
    lookup->SetEnabled(false);
    client->SetEnabled(false);
    user->SetEnabled(false);
    Status("Looking up fingerprints and releases…");
    try {
      attempt = std::make_shared<Lookup>();
      std::thread(&Lookup::Run, attempt, BMessenger(this), paths, std::move(id), std::move(token)).detach();
    } catch (const std::exception&) {
      attempt.reset();
      lookup->SetEnabled(true);
      client->SetEnabled(true);
      user->SetEnabled(true);
      if (writeAccepted) writeAccepted->SetEnabled(true);
      Status("Could not start the music lookup.");
    }
  }

  void FinishLookup() {
    if (!attempt) return;
    std::string error;
    {
      std::lock_guard<std::mutex> guard(attempt->lock);
      result = std::move(attempt->results);
      error = std::move(attempt->error);
    }
    attempt.reset();
    if (writeAccepted) writeAccepted->SetEnabled(!result);
    lookup->SetEnabled(true);
    client->SetEnabled(true);
    user->SetEnabled(true);
    if (!result) {
      Status(error.empty() ? "The music lookup failed." : error);
      return;
    }
    chosen.assign(result->sources.size(), -1);
    const bool any = !result->releases.empty() ||
        std::any_of(result->matches.begin(), result->matches.end(), [](const auto& m) { return !m.empty(); });
    if (!any) {
      Status("No matches found. Nothing was changed.");
      return;
    }
    releaseList->AddItem(new BStringItem("Individual recordings"));
    for (const auto& release : result->releases) {
      std::string label = release.artist.empty() ? release.title : release.artist + " · " + release.title;
      if (!release.year.empty()) label += " · " + release.year;
      if (!release.country.empty()) label += " · " + release.country;
      releaseList->AddItem(new BStringItem((label + " [" + release.id + "]").c_str()));
    }
    for (const auto& source : result->sources)
      trackList->AddItem(new BStringItem(std::filesystem::path(source.path).filename().c_str()));
    releaseList->Select(0);
    trackList->Select(0);
    ShowMode();
  }

  const MusicTags* Choice(size_t i) const {
    const int32 mode = releaseList->CurrentSelection();
    if (mode > 0 && static_cast<size_t>(mode) <= result->releases.size())
      return &result->releases[mode - 1].tracks[i];
    if (mode == 0 && chosen[i] >= 0)
      return &result->matches[i][chosen[i]].tags;
    return nullptr;
  }

  void ShowChoices() {
    if (!result || chosen.empty() || !trackList->CountItems() || saving) return;
    size_t count = 0;
    for (size_t i = 0; i < chosen.size(); ++i) {
      auto* item = static_cast<BStringItem*>(trackList->ItemAt(i));
      std::string text = std::filesystem::path(result->sources[i].path).filename().string();
      if (const auto* tags = Choice(i)) {
        ++count;
        text += " → " + Caption(*tags);
      }
      item->SetText(text.c_str());
      item->Update(trackList, be_plain_font);
      trackList->InvalidateItem(i);
    }
    apply->SetEnabled(count > 0);
    if (count)
      Status(std::to_string(count) + " of " + std::to_string(chosen.size()) +
             " files selected. Only Listi's displayed metadata will change.");
    else
      Status(result->releases.empty() ? "Choose a recording for a file; other files stay unchanged."
                                     : "Choose a release, or choose individual recordings for the files.");
  }

  void ShowMode() {
    ShowRecordings();
    ShowChoices();
  }

  void ShowRecordings() {
    const int32 i = result && !saving && releaseList->CurrentSelection() == 0
                      ? trackList->CurrentSelection() : -1;
    // Programmatic Select() and mouse/keyboard selection both queue notices.
    // A late notice for the same track must not rebuild the choices underneath
    // a click. Before moving to another track, retain the actual selected row.
    if (i == recordingTrack) return;
    if (RememberRecording()) ShowChoices();
    recordingTrack = -1;
    Empty(recordingList);
    if (i < 0 || static_cast<size_t>(i) >= chosen.size()) return;
    recordingTrack = i;
    recordingList->AddItem(new BStringItem(result->matches[i].empty() ?
                                           "No matches for this file" : "Leave unchanged"));
    for (const auto& match : result->matches[i])
      recordingList->AddItem(new BStringItem((Caption(match.tags) + " [" + match.id + "]").c_str()));
    recordingList->Select(chosen[i] + 1);
  }

  bool RememberRecording() {
    const int32 i = recordingTrack;
    if (!result || saving || i < 0 || static_cast<size_t>(i) >= chosen.size()) return false;
    const int32 row = recordingList->CurrentSelection();
    if (row < 0 || static_cast<size_t>(row) > result->matches[i].size() || chosen[i] == row - 1)
      return false;
    chosen[i] = row - 1;
    return true;
  }

  void Apply() {
    if (saving || attempt || !result || !apply->IsEnabled()) return;
    RememberRecording();
    std::vector<MusicChoice> choices;
    for (size_t i = 0; i < chosen.size(); ++i)
      if (const auto* tags = Choice(i))
        choices.push_back({result->sources[i], *tags});
    if (choices.empty()) return;
    saving = true;
    apply->SetEnabled(false);
    cancel->SetEnabled(false);
    lookup->SetEnabled(false);
    client->SetEnabled(false);
    user->SetEnabled(false);
    Status("Saving display metadata in Listi…");
    BMessenger done(this);
    auto save = [target = owner, done, choices = std::move(choices)] {
      BMessage completed(kSaved);
      try {
        SaveRecognizedMusic(choices);
        std::set<std::string> folders;
        for (const auto& choice : choices)
          folders.insert(std::filesystem::path(choice.source.path).parent_path().string());
        for (const auto& folder : folders) {
          BMessage notice(kMusicRecognitionApplied);
          notice.AddString("folder", folder.c_str());
          target.SendMessage(&notice);
        }
      } catch (const std::exception& problem) {
        completed.AddString("error", problem.what());
      }
      done.SendMessage(&completed);
    };
    try { std::thread(std::move(save)).detach(); }
    catch (const std::exception&) {
      BMessage failed(kSaved);
      failed.AddString("error", "Could not start saving the music selection.");
      PostMessage(&failed);
    }
  }

  BMessenger owner;
  std::vector<std::string> paths;
  BButton *lookup, *apply, *cancel;
  BButton* writeAccepted = nullptr;
  BTextControl *client, *user;
  BStringView* status;
  BListView *releaseList, *trackList, *recordingList;
  std::shared_ptr<Lookup> attempt;
  std::unique_ptr<MusicResults> result;
  std::vector<int32> chosen;
  int32 recordingTrack = -1;
  bool saving = false;
};
}

void OpenMusicRecognitionWindow(BMessenger owner, std::vector<std::string> paths) {
  (new RecognitionWindow(owner, std::move(paths)))->Show();
}
} // namespace Listi
