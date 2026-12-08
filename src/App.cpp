// SPDX-License-Identifier: MIT
#include "PlaybackPolicy.h"
#include "SftpCopyTest.h"
#include "ReadWorker.h"
#include "ApplicationServices.h"
#include "FolderHistory.h"
#include "ArchiveEditor.h"
#include "ArchivePasswords.h"
#include "ArchivePasswordWindow.h"
#include "Common.h"
#include "FileOperation.h"
#include "InspectorEditor.h"
#include "MainWindow.h"
#include "StdinPathRequest.h"
#include "WindowOverview.h"
#include "MessageStore.h"
#include "OpenWith.h"
#include "PropertiesWindow.h"
#include "SavedPlaces.h"
#include "SavedSearches.h"
#include "SearchHistory.h"
#include <Application.h>
#include <Alert.h>
#include <Window.h>
#include <Directory.h>
#include <Path.h>
#include <map>
#include <mutex>
#include <vector>
#include <utility>
#include <unistd.h>
#include <cstring>
#include <exception>

namespace {
constexpr uint32 kConfirmAppCLIQuit = 'accl';
}

class App : public BApplication {
  BLooper *services = nullptr;
  Preferences prefs;
  Listi::SavedPlaces places;
  Listi::SavedSearches searches;
  bool placesWritable = false, searchesWritable = false;
  std::map<int64, BMessenger> browsers;
  std::mutex requestLock;
  std::vector<BrowserRequest> requests;
  bool ready = false;
  std::vector<std::string> initialHistory;
  BMessenger cliQuitAlert;
  bool closeCLIOnQuit = false;

  void Broadcast(BMessage *message) {
    for (auto &entry : browsers)
      entry.second.SendMessage(message);
  }
  BWindow *Open(BrowserRequest request) {
    request.localLayout = !browsers.empty();
    auto *window = CreateMainWindow(prefs, BMessenger(services), places,
        placesWritable, searches, searchesWritable, std::move(request),
        [this](BrowserRequest next) { return Queue(std::move(next)); });
    auto *working = static_cast<Listi::WorkingWindow *>(window);
    browsers.emplace(working->WindowId(), BMessenger(window));
    window->Show();
    return window;
  }
  void Drain() {
    std::vector<BrowserRequest> pending;
    {
      std::lock_guard<std::mutex> guard(requestLock);
      pending.swap(requests);
    }
    for (auto &request : pending) {
      if (request.external && !browsers.empty()) {
        auto opening = prefs.folderOpening;
        if (opening == Preferences::Ask) {
          std::string question = "Open " + request.path + " in a new window or a folder tab?";
          int32 choice = (new BAlert("Open folder", question.c_str(), "Cancel",
                                     "Window", "Tab"))->Go();
          if (choice < 1) continue;
          opening = choice == 2 ? Preferences::NewTab : Preferences::NewWindow;
        }
        if (opening == Preferences::NewTab) {
          BMessage tab(kExternalTab);
          tab.AddString("path", request.path.c_str());
          if (browsers.begin()->second.SendMessage(&tab) == B_OK)
            continue;
        }
      }
      Open(std::move(request));
    }
  }
  void LaunchDirectory(const char *path, bool forceWindow = false) {
    BDirectory directory(path);
    BEntry entry;
    BPath normalized;
    if (directory.GetEntry(&entry) == B_OK && entry.GetPath(&normalized) == B_OK)
      Queue({normalized.Path(), {}, {}, false, !forceWindow});
  }

public:
  bool Queue(BrowserRequest request) {
    std::lock_guard<std::mutex> guard(requestLock);
    requests.emplace_back(std::move(request));
    if (PostMessage(kNewBrowser) == B_OK)
      return true;
    requests.pop_back();
    return false;
  }
  void ArgvReceived(int32 argc, char **argv) override {
    int index = argc > 1 && !strcmp(argv[1], "--new-window") ? 2 : 1;
    if (argc > index) {
      const char *cwd = CurrentMessage() ? CurrentMessage()->GetString("cwd", nullptr) : nullptr;
      BPath path(argv[index]);
      if (cwd && argv[index][0] != '/')
        path.SetTo(cwd, argv[index], true);
      if (path.Path())
        LaunchDirectory(path.Path(), index == 2);
    } else if (index == 2)
      Queue({});
  }
  void RefsReceived(BMessage *message) override {
    entry_ref ref;
    for (int32 i = 0; message->FindRef("refs", i, &ref) == B_OK; ++i) {
      BEntry entry(&ref, true);
      BPath path;
      if (entry.GetPath(&path) == B_OK)
        LaunchDirectory(path.Path());
    }
  }
  App() : BApplication(kSignature) {}
  ~App() {
    Listi::StopArchivePasswords();
    if (services && services->Lock())
      services->Quit();
    // Windows and write-capable services have finished their normal shutdown.
    // Do not run kit/static destructors underneath a stranded read thread.
    if (!Listi::DrainReadWorkers(500000))
      _exit(0);
  }
  void ReadyToRun() override {
    InstallArchivePasswordWindow();
    BMessage settings;
    std::string settingsError;
    try {
      settings = Listi::LoadMessageStore(SettingsPath().String());
      prefs.Load(settings);
    } catch (const std::exception &e) {
      settingsError = e.what();
    }
    Listi::embeddedPlaybackEnabled = prefs.embeddedPlayback;
    services = CreateApplicationServices(BMessenger(this), settingsError.empty());
    services->Run();
    std::string placesError;
    try {
      places = Listi::SavedPlaces::Load(SettingsPath("Lister_places").String());
    } catch (const std::exception &e) {
      placesError = e.what();
    }
    std::string searchesError;
    try {
      searches =
          Listi::SavedSearches::Load(SettingsPath("Lister_searches").String());
    } catch (const std::exception &e) {
      searchesError = e.what();
    }
    placesWritable = placesError.empty();
    searchesWritable = searchesError.empty();
    ready = true;
    Drain();
    if (browsers.empty())
      Open({});
    for (const auto &path : initialHistory)
      Listi::OpenFolderHistory(path.c_str());
    initialHistory.clear();
    auto &firstWindow = browsers.begin()->second;
    if (settingsError.empty() && settings.what == 'none') {
      BMessage guide(Listi::kShowLayoutGuide);
      guide.AddBool("firstRun", true);
      firstWindow.SendMessage(&guide);
    }
    if (!settingsError.empty()) {
      settingsError =
          "Could not load preferences. Changes apply only to this session; the original settings file is preserved: " +
          settingsError;
      PostMainWindowNotice(settingsError.c_str());
    }
    if (!searchesError.empty()) {
      searchesError =
          "Saved searches could not be loaded. The file has been preserved; changes are disabled. " +
          searchesError;
      PostMainWindowNotice(searchesError.c_str());
    }
    if (!placesError.empty()) {
      placesError =
          "Saved places could not be loaded. The file has been preserved; changes are disabled. " +
          placesError;
      PostMainWindowNotice(placesError.c_str());
    }
  }
  bool QuitRequested() override {
    const bool closeCLI = std::exchange(closeCLIOnQuit, false);
    if (CurrentMessage() && CurrentMessage()->GetBool("lastBrowser", false)) {
      Drain();
      if (!browsers.empty())
        return false; // A queued window request superseded automatic exit.
    }
    if (!CheckSharedQuitBlockers())
      return false;
    std::vector<BMessenger> cliOwners;
    for (const auto &entry : browsers) {
      auto target = entry.second;
      if (!target.IsValid())
        continue;
      if (target.LockTargetWithTimeout(500000) != B_OK) {
        ShowQuitBlocker("A Listi window is busy. Wait for it to respond, then try again.");
        return false;
      }
      BLooper *looper = nullptr;
      target.Target(&looper);
      auto *window = static_cast<BWindow *>(looper);
      const bool allowed = CheckBrowserQuitBlockers(window);
      if (allowed && BrowserHasCLIs(window))
        cliOwners.push_back(target);
      looper->Unlock();
      if (!allowed)
        return false;
    }
    if (services) {
      BMessage fence(kDrainServices), reply;
      if (BMessenger(services).SendMessage(&fence, &reply, 500000, 2000000) != B_OK) {
        ShowQuitBlocker("Listi is still processing requests. Wait for them to finish, then try again.");
        return false;
      }
    }
    if (!cliOwners.empty() && !closeCLI) {
      if (!cliQuitAlert.IsValid())
        cliQuitAlert = ConfirmClosingCLIs(BMessenger(this), kConfirmAppCLIQuit, true);
      return false;
    }
    for (auto &target : cliOwners) {
      if (!target.IsValid())
        continue;
      if (target.LockTargetWithTimeout(500000) != B_OK) {
        ShowQuitBlocker("A Listi window is busy. Wait for it to respond, then try again.");
        return false;
      }
      BLooper *looper = nullptr;
      target.Target(&looper);
      const bool closed = CloseBrowserCLIs(static_cast<BWindow *>(looper));
      looper->Unlock();
      if (!closed)
        return false;
    }
    // Haiku can close independently registered windows in either order.
    // Return each popup's live view to its owner before the native quit loop.
    const auto suspendOperations = [this](bool suspend) {
      bool all = true;
      for (const auto &entry : browsers) {
        const auto &target = entry.second;
        if (!target.IsValid())
          continue;
        if (target.LockTargetWithTimeout(500000) != B_OK) {
          all = false;
          continue;
        }
        BLooper *looper = nullptr;
        target.Target(&looper);
        SuspendBrowserOperationsWindow(static_cast<BWindow *>(looper), suspend);
        looper->Unlock();
      }
      return all;
    };
    if (!suspendOperations(true) || !BApplication::QuitRequested()) {
      suspendOperations(false);
      ShowQuitBlocker("A Listi window is not ready to close. Check open windows or wait for their work to finish, then try again.");
      return false;
    }
    return true;
  }
  void MessageReceived(BMessage *m) override {
    if (m->what == Listi::kOpenStdinPaths || m->what == Listi::kOpenNulPaths) {
      const char *folder = m->GetString("folder", "");
      const void *data = nullptr;
      ssize_t size = 0;
      if (folder[0] != '/' || m->FindData("paths", B_RAW_TYPE, &data, &size) != B_OK ||
          size <= 0 || size_t(size) > Listi::kStdinPathsLimit) return;
      BrowserRequest request;
      request.path = folder;
      request.stdinPaths.emplace(static_cast<const char *>(data), size_t(size));
      request.nulPaths = m->what == Listi::kOpenNulPaths;
      if (Listi::ValidStdinPaths(*request.stdinPaths, request.nulPaths))
        Queue(std::move(request));
      return;
    }
    if (m->what == kConfirmAppCLIQuit) {
      cliQuitAlert = {};
      if (m->GetInt32("which", 0) == 1)
        closeCLIOnQuit = PostMessage(B_QUIT_REQUESTED) == B_OK;
      return;
    }
    if (m->what == Listi::kFolderHistory) {
      const auto *path = m->GetString("source", "");
      if (*path == '/') {
        if (ready) Listi::OpenFolderHistory(path);
        else initialHistory.emplace_back(path);
      }
      return;
    }
    if (m->what == kNewBrowser) {
      if (ready)
        Drain();
      return;
    }
    if (m->what == B_SILENT_RELAUNCH && prefs.separateWindows) {
      Queue({});
      return;
    }
    if (m->what == kVolumeUnavailable) {
      Broadcast(m);
      return;
    }
    if (m->what == kBrowserClosed) {
      browsers.erase(m->GetInt64("id", -1));
      if (browsers.empty()) {
        BMessage last(B_QUIT_REQUESTED);
        last.AddBool("lastBrowser", true);
        PostMessage(&last);
      }
      return;
    }
    if (m->what == kSharedPreferences || m->what == kSavePreferences) {
      if (m->what == kSharedPreferences) {
        prefs.ApplyShared(*m);
        Listi::embeddedPlaybackEnabled = prefs.embeddedPlayback;
        Broadcast(m);
      } else {
        // Only the primary window supplies layout. Its copy of global fields
        // may predate another window's edit still waiting for broadcast.
        BMessage shared = prefs.SharedChanges();
        prefs.Load(*m);
        prefs.ApplyShared(shared);
      }
      BMessage saved = prefs.Save();
      saved.what = kSavePreferences;
      BMessenger origin;
      if (m->FindMessenger("origin", &origin) == B_OK)
        saved.AddMessenger("origin", origin);
      BMessenger(services).SendMessage(&saved);
      return;
    }
    if (m->what == 'isav' || m->what == Listi::kSearchHistoryChanged || m->what == kMusicRecognitionApplied) {
      SendNotices(m->what, m);
      return;
    }
    if (m->what == kPlacesSaved || m->what == kSearchesSaved) {
      BMessage snapshot;
      if (m->FindMessage("snapshot", &snapshot) == B_OK) {
        if (m->what == kPlacesSaved)
          places = Listi::SavedPlaces::FromMessage(snapshot);
        else
          searches = Listi::SavedSearches::FromMessage(snapshot);
        Broadcast(m);
      } else {
        BMessenger origin;
        if (m->FindMessenger("origin", &origin) == B_OK)
          origin.SendMessage(m);
      }
      return;
    }
    if (m->what == kServiceError) {
      BMessage error(*m);
      error.what = kInlineNotice;
      BMessenger origin;
      if (m->FindMessenger("origin", &origin) == B_OK) {
        origin.SendMessage(&error);
      } else if (prefs.popupFeedback) {
        // A service-wide failure has no originating browser. Show it once.
        for (const auto &browser : browsers) {
          if (browser.second.SendMessage(&error) == B_OK)
            break;
        }
      } else {
        Broadcast(&error);
      }
      return;
    }
    BApplication::MessageReceived(m);
  }
};
namespace Listi {
int VirtualTest(const std::string &, const std::string &);
}
int main(int argc, char **argv) {
  if (argc == 5 && !strcmp(argv[1], "--sftp-copy-test"))
    return Listi::SftpCopyTest(argv[2], argv[3], argv[4]);
  if (argc == 4 && !strcmp(argv[1], "--virtual-test"))
    return Listi::VirtualTest(argv[2], argv[3]);
  if (argc > 1 && !strcmp(argv[1], "--self-test"))
    return Listi::SelfTest();
  App app;
  app.Run();
  return 0;
}
