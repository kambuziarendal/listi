// SPDX-License-Identifier: MIT
#include "Common.h"
#include "MainWindow.h"
#include "MediaFolderKindWindow.h"
#include "MessageStore.h"
#include "Pane.h"
#include "PanelTools.h"
#include "SavedSearches.h"
#include <Application.h>
#include <Autolock.h>
#include <Button.h>
#include <CheckBox.h>
#include <MenuBar.h>
#include <MenuField.h>
#include <MenuItem.h>
#include <StringView.h>
#include <Window.h>
#include <filesystem>
#include <iostream>
#include <thread>

namespace fs = std::filesystem;
using namespace Listi;
namespace {
fs::path settings;
void Require(bool ok, const std::string &reason) {
  if (!ok) throw std::runtime_error(reason);
}
template<class F> void Wait(const char *reason, F ready) {
  auto until = system_time() + 10000000;
  do {
    if (ready()) return;
    snooze(20000);
  } while (system_time() < until);
  throw std::runtime_error(reason);
}

BWindow *Find(const char *title) {
  BWindow *found = nullptr;
  Wait(title, [&] {
    for (int32 i = 0; i < be_app->CountWindows(); ++i) {
      auto *w = be_app->WindowAt(i);
      if (!w) continue;
      BAutolock lock(w);
      if (lock.IsLocked() && std::string(w->Title()) == title) {
        found = w;
        return true;
      }
    }
    return false;
  });
  return found;
}
template<class Parent> void Click(Parent &w, const char *name) {
  auto *b = dynamic_cast<BButton *>(w.FindView(name));
  Require(b && !b->IsHidden() && b->IsEnabled() && b->Invoke() == B_OK,
          std::string("cannot click visible enabled button: ") + name);
}

Preferences Stored() {
  Preferences p;
  p.Load(LoadMessageStore((settings / "prefs").string()));
  return p;
}

// Exercise the browser's actual preference deltas, independently recording
// them at the app boundary; never read or alter the user's settings file.
class FixtureApp : public BApplication {
public:
  FixtureApp() : BApplication("application/x-vnd.Listi-MediaFolderHintsTest") {}
  void MessageReceived(BMessage *m) override {
    if (m->what == kSharedPreferences) {
      auto value = Stored();
      value.ApplyShared(*m);
      SaveMessageStore((settings / "prefs").string(), value.Save());
    } else BApplication::MessageReceived(m);
  }
};

void CheckPreferenceMerge() {
  Preferences base;
  BMessage staleDialog = base.Save();
  Preferences left = base, right = base;
  left.dismissedMediaHints.insert(Preferences::MediaHintKey("/fixture/left", 42));
  right.dismissedMediaHints.insert(Preferences::MediaHintKey("/fixture/right", 43));
  Preferences merged = base;
  merged.ApplyShared(right.SharedChanges(&base));
  merged.ApplyShared(left.SharedChanges(&base));
  BMessage empty;
  staleDialog.AddMessage("sharedChanges", &empty);
  merged.ApplyDialog(staleDialog);
  Preferences restored;
  restored.Load(merged.Save());
  Require(restored.MediaHintDismissed("/fixture/left", 42) &&
          restored.MediaHintDismissed("/fixture/right", 43) &&
          !restored.MediaHintDismissed("/fixture/left", 45),
          "independent dismissals survive a stale dialog and settings round-trip");
}

void SetSuggestions(BWindow &w, bool enabled) {
  {
    BAutolock lock(&w);
    w.MenusBeginning();
    auto *item = static_cast<BMenuBar *>(w.FindView("menu"))->FindItem(kPreferences);
    Require(item && item->IsEnabled() && static_cast<BInvoker *>(item)->Invoke() == B_OK,
            "Settings menu");
  }
  auto *dialog = Find("Listi settings");
  {
    BAutolock lock(dialog);
    auto *categories = dynamic_cast<BMenuField *>(dialog->FindView("settings category"));
    auto *item = categories ? categories->Menu()->FindItem("Workflow") : nullptr;
    Require(item && static_cast<BInvoker *>(item)->Invoke() == B_OK, "open Workflow");
  }
  Wait("Workflow suggestions checkbox", [&] {
    BAutolock lock(dialog);
    auto *box = dynamic_cast<BCheckBox *>(dialog->FindView("show media folder hints"));
    if (!box || box->IsHidden()) return false;
    Require(std::string(box->Label()) == "Show media folder suggestions" &&
            (box->Value() == B_CONTROL_ON) != enabled, "initial global toggle");
    box->SetValue(enabled ? B_CONTROL_ON : B_CONTROL_OFF);
    Click(*dialog, "settings save");
    return true;
  });
  Wait("private settings stored", [&] { return Stored().showMediaFolderHints == enabled; });
}

void Browser(const fs::path &root, const fs::path &folder, const std::string &action) {
  auto prefs = Stored();
  CheckPreferenceMerge();
  const bool previouslyOff = action == "disabled" || action == "enable";
  Require(prefs.showMediaFolderHints != previouslyOff, "global preference on fresh opening");
  prefs.workspace = Workspace::tviskipt;
  auto *window = CreateMainWindow(prefs, {}, {}, false, {}, false);
  auto &active = static_cast<PanelTools *>(window->FindView("second panel tools"))->Files();
  auto &other = static_cast<PanelTools *>(window->FindView("first panel tools"))->Files();
  other.Navigate((root / "Ordinary").c_str());
  active.Navigate(folder.c_str());
  window->Show();
  Wait("regular paths ready", [&] {
    BAutolock lock(window);
    if (active.IsScanning() || !active.LocationValid() || folder != active.Path() ||
        other.IsScanning() || !other.LocationValid()) return false;
    active.FocusList();
    const auto leaf = fs::directory_iterator(folder)->path().filename().string();
    Require(active.MatchPattern(leaf.c_str(), true) == 1, "select one file");
    return true;
  });
  std::vector<std::string> selection;
  {
    BAutolock lock(window);
    selection = active.Selected();
    Require(selection.size() == 1, "selection control");
  }
  auto visible = [&] {
    auto *strip = active.FindView("media folder hint");
    return strip && !strip->IsHidden();
  };
  const bool expectHint = action == "Movies" || action == "Series" ||
                          action == "dismiss" || action == "disable";
  auto waitHint = [&] {
    Wait("visible suggestion for active Files pane", [&] {
      BAutolock lock(window);
      const auto *kind = folder.filename() == "Records" ? "Music" :
                         folder.filename() == "Episodes" ? "Series" : "Movies";
      auto *label = dynamic_cast<BStringView *>(active.FindView("media hint text"));
      auto *inactive = other.FindView("media folder hint");
      return visible() && label && std::string(label->Text()) == std::string("Suggested: ") + kind &&
             inactive && inactive->IsHidden();
    });
  };
  if (expectHint) waitHint();
  if (action == "disable" || action == "enable") {
    SetSuggestions(*window, action == "enable");
    if (action == "enable") waitHint();
    else Wait("hide suggestion after disabling", [&] {
      BAutolock lock(window); return !visible();
    });
  }
  if ((!expectHint && action != "enable") || action == "disable") {
    // Assert absence across several window pulses, not only the first frame
    // after the directory scan. Positive cases use the same real directory path.
    for (int i = 0; i < 20; ++i) {
      { BAutolock lock(window); Require(!visible(), "unexpected folder suggestion"); }
      snooze(50000);
    }
  }
  if (action == "dismiss") {
    { BAutolock lock(window); Click(active, "media hint dismiss"); }
    Wait("dismissal serialized for this folder", [&] {
      BAutolock lock(window);
      return !visible() && Stored().MediaHintDismissed(folder.string(), active.FolderIdentity().second);
    });
  }
  if (action == "dismissed") {
    BAutolock lock(window);
    Require(prefs.MediaHintDismissed(folder.string(), active.FolderIdentity().second),
            "durable dismissal belongs to this directory");
  }
  const bool reopening = action == "reopenMovies" || action == "reopenSeries";
  if (reopening || action == "Movies" || action == "Series" || action == "Video" || action == "reject") {
    {
      BAutolock lock(window);
      if (expectHint) Click(active, "media hint edit");
      else {
        window->MenusBeginning();
        auto *item = static_cast<BMenuBar *>(window->FindView("menu"))->FindItem(kInspectMediaFolder);
        Require(item && item->IsEnabled() && static_cast<BInvoker *>(item)->Invoke() == B_OK,
                "ordinary explicit editor remains available without a suggestion");
      }
    }
    auto *editor = Find("Folder media type");
    auto saved = [&](const std::string &what) {
      auto *v = dynamic_cast<BStringView *>(editor->FindView("media saved type"));
      return v && std::string(v->Text()) == "Saved type: " + what;
    };
    Wait("editor offered a choice, not an automatic label", [&] {
      BAutolock lock(editor); return saved(reopening ? action.substr(6) : "None");
    });
    if (action == "reject") {
      BAutolock lock(editor);
      for (const char *name : {"Music", "Podcast", "Audiobook", "Video", "Movies", "Series"}) {
        auto *b = dynamic_cast<BButton *>(editor->FindView(("media " + std::string(name)).c_str()));
        Require(b && !b->IsEnabled(), std::string("unsafe offer: ") + name);
      }
    } else if (!reopening) {
      { BAutolock lock(editor); Click(*editor, ("media " + action).c_str()); }
      Wait("explicit choice persisted in editor", [&] {
        BAutolock lock(editor); return saved(action);
      });
    }
    Require(editor->Lock(), "close editor");
    editor->Quit();
  }
  {
    BAutolock lock(window);
    Require(selection == active.Selected() && folder == active.Path(),
            "suggestion left file selection and directory intact");
  }
  Require(window->Lock(), "close browser");
  window->Quit();
  std::cout << "PASS Files suggestion: " << folder.filename() << " / " << action << std::endl;
}
}

extern "C" BString __wrap__Z12SettingsPathPKc(const char *name) {
  return (settings / name).c_str();
}
int main(int argc, char **argv) {
  if (argc != 4) return 1;
  const fs::path root = fs::canonical(argv[1]);
  settings = root / "settings";
  fs::create_directories(settings);
  FixtureApp app;
  int status = 0;
  std::thread driver([&] {
    try { Browser(root, root / argv[2], argv[3]); }
    catch (const std::exception &e) { std::cerr << "FAIL " << e.what() << std::endl; status = 1; }
    be_app->PostMessage(B_QUIT_REQUESTED);
  });
  app.Run();
  driver.join();
  return status;
}
