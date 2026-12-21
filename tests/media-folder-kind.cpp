// SPDX-License-Identifier: MIT
#include "Common.h"
#include "ImagePreview.h"
#include "MainWindow.h"
#include "MediaFolderKind.h"
#include "MediaFolderKindWindow.h"
#include "Pane.h"
#include "PanelTools.h"
#include "SavedSearches.h"
#include <Application.h>
#include <Autolock.h>
#include <Button.h>
#include <ColumnListView.h>
#include <Looper.h>
#include <ListView.h>
#include <StringItem.h>
#include <MenuBar.h>
#include <MenuItem.h>
#include <Node.h>
#include <StringView.h>
#include <Window.h>
#include <atomic>
#include <cstring>
#include <fs_attr.h>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <sys/stat.h>

namespace fs = std::filesystem;
using namespace Listi;
static fs::path settings;
extern "C" BString __wrap__Z12SettingsPathPKc(const char *name) {
  return (settings / name).c_str();
}
namespace {
void Check(bool ok, const std::string &why) {
  if (!ok) throw std::runtime_error(why);
}
template<class F> void Wait(const char *why, F done) {
  const auto until = system_time() + 10000000;
  do {
    if (done()) return;
    snooze(20000);
  } while (system_time() < until);
  throw std::runtime_error(why);
}

void Refused(const MediaFolderInspection &shown, MediaFolderKind request) {
  try {
    ApplyMediaFolderKind(shown, request);
  } catch (const std::runtime_error &) {
    return;
  }
  throw std::runtime_error("Accepted stale or incompatible choice: " + shown.path);
}
void Unmarked(const fs::path &folder) {
  BNode node(folder.c_str());
  attr_info info;
  Check(node.InitCheck() == B_OK &&
        node.GetAttrInfo(kMediaFolderKindAttribute, &info) == B_ENTRY_NOT_FOUND,
        "Unexpected folder attribute: " + folder.string());
}

void ChangedOrUnsupported(const fs::path &root) {
  const auto folder = root / "changes", member = folder / "clip.mp4";
  fs::create_directory(folder);
  auto inspect = [&] { return InspectMediaFolder(folder.string()); };
  auto reject = [&](const MediaFolderInspection &shown) {
    Refused(shown, MediaFolderKind::Music);
    Unmarked(folder);
  };
  reject(inspect()); // empty folder
  fs::copy_file(root/"audio/voice.mp4", member);
  auto shown = inspect();
  Check(shown.Allows(MediaFolderKind::Music), "audio-only control");
  std::ofstream(folder/".sidecar") << "not audio";
  reject(shown);
  reject(inspect()); // a hidden sidecar is still a member
  fs::remove(folder/".sidecar");

  shown = inspect();
  fs::rename(member, root/"original.mp4");
  fs::copy_file(root/"original.mp4", member);
  reject(shown); // same name and same bytes, different inode
  fs::create_directory(folder/"subfolder");
  reject(inspect());
  fs::remove(folder/"subfolder");
  fs::create_symlink(member, folder/"alias");
  reject(inspect());
  fs::remove(folder/"alias");
  Check(mkfifo((folder/"stream").c_str(), 0600) == 0, "create FIFO fixture");
  reject(inspect()); // must not wait for a pipe writer
  fs::remove(folder/"stream");

  shown = inspect();
  fs::rename(folder, root/"old");
  fs::create_directory(folder);
  fs::copy_file(root/"original.mp4", member);
  reject(shown); // same path now names a different directory
  Unmarked(root/"old");
  shown = inspect();
  BNode node(folder.c_str());
  const char future[] = "FutureLabel";
  Check(node.WriteAttr(kMediaFolderKindAttribute, B_STRING_TYPE, 0, future,
                       sizeof(future)) == ssize_t(sizeof(future)), "write foreign marker");
  Refused(shown, MediaFolderKind::Music);
  Refused(inspect(), MediaFolderKind::None);
  char raw[sizeof(future)]{};
  Check(node.ReadAttr(kMediaFolderKindAttribute, B_STRING_TYPE, 0, raw, sizeof(raw))
        == ssize_t(sizeof(raw)) && !memcmp(raw, future, sizeof(raw)),
        "foreign string preserved byte for byte");
  Check(node.RemoveAttr(kMediaFolderKindAttribute) == B_OK, "reset private fixture");
  shown = inspect();
  Check(chmod(folder.c_str(), 0555) == 0, "make private folder read only");
  reject(shown);
  reject(inspect());
  Check(chmod(folder.c_str(), 0755) == 0, "restore private folder permissions");
  std::cout << "PASS empty, stale folder/member/marker, sidecar, subfolder, "
               "link, FIFO, read-only and foreign markers\n";
}

// Observe the normal application-service boundary without launching a user's player.
class OpenReceiver : public BLooper {
public:
  std::string expected;
  std::atomic<bool> seen{false};
  explicit OpenReceiver(const fs::path &path) : expected(path.string()) {}
  void MessageReceived(BMessage *message) override {
    if (message->what == kOpenPaths)
      seen = expected == message->GetString("path", "");
    else
      BLooper::MessageReceived(message);
  }
};

BButton *Button(BWindow &window, const char *name) {
  auto *button = dynamic_cast<BButton *>(window.FindView(name));
  Check(button != nullptr, std::string("missing button: ") + name);
  return button;
}

bool SavedType(BWindow &dialog, const std::string &value) {
  auto *label = dynamic_cast<BStringView *>(dialog.FindView("media saved type"));
  return label && std::string(label->Text()) == "Saved type: " + value;
}

void BookChoice(BWindow &dialog, const fs::path &folder, const std::string &action,
                const std::string &initial) {
  const bool ebook = folder.filename() == "Reading";
  const bool audio = folder.filename() == "Listening";
  const auto target = ebook ? "Ebook" : "Audiobook";
  const auto title = ebook ? "Harbour log.epub" : "Harbour log.m4b";
  const auto file = folder / title;
  {
    BAutolock lock(&dialog);
    Check(Button(dialog, "media Ebook")->IsEnabled() == (ebook && initial != "Ebook"),
          "Ebook offered only for readable book collections");
    Check(Button(dialog, "media Audiobook")->IsEnabled() == (audio && initial != "Audiobook"),
          "Audiobook offered only for audio collections");
    if (action == "book-reject") return;
    if (action == "book-choose")
      Check(Button(dialog, ("media " + std::string(target)).c_str())->Invoke() == B_OK,
            "explicit book type choice");
  }
  if (action == "book-choose") {
    Wait("visible saved label", [&] {
      BAutolock lock(&dialog);
      return SavedType(dialog, target);
    });
    return;
  }
  if (ebook && action == "book-select") {
    BAutolock lock(&dialog);
    auto *list = dynamic_cast<BListView *>(dialog.FindView("media book titles"));
    Check(list && list->CountItems() == 2 && list->CurrentSelection() < 0 &&
          !Button(dialog, "media open")->IsEnabled(), "several books require a choice");
    int32 index = -1;
    for (int32 i = 0; i < list->CountItems(); ++i) {
      auto *item = dynamic_cast<BStringItem *>(list->ItemAt(i));
      if (item && item->Text() == std::string(title)) index = i;
    }
    Check(index >= 0, "wanted title in the visible list");
    list->Select(index);
  }
  const bool replace = action == "book-replaced";
  const auto original = folder.parent_path() / "original.epub";
  if (replace) {
    fs::rename(file, original);
    fs::copy_file(original, file); // same bytes and name, new node
  }
  Wait("explicit book open action", [&] {
    BAutolock lock(&dialog);
    auto *open = Button(dialog, "media open");
    const auto label = ebook ? "Open in Inspector" : "Open audiobooks";
    return !open->IsHidden() && open->IsEnabled() && std::string(open->Label()) == label &&
           open->Invoke() == B_OK;
  });
  if (replace) {
    Wait("stale chosen book refused before opening", [&] {
      BAutolock lock(&dialog);
      return SavedType(dialog, "Not verified") && !Button(dialog, "media open")->IsEnabled();
    });
    for (int32 i = 0; i < be_app->CountWindows(); ++i) {
      auto *w = be_app->WindowAt(i);
      if (!w) continue;
      BAutolock lock(w);
      Check(!lock.IsLocked() || std::string(w->Title()) != "Listi: Book Inspector",
            "the replacement was opened");
    }
    fs::rename(file, folder.parent_path() / "replacement.epub");
    fs::rename(original, file);
    return;
  }
  BWindow *opened = nullptr;
  Wait("selected book path reached the correct reading/listening window", [&] {
    for (int32 i = 0; i < be_app->CountWindows(); ++i) {
      auto *w = be_app->WindowAt(i);
      if (!w) continue;
      BAutolock lock(w);
      if (!lock.IsLocked()) continue;
      if (ebook && std::string(w->Title()) == "Listi: Book Inspector") {
        auto *preview = dynamic_cast<ImagePreview *>(w->FindView("inspector"));
        if (preview && preview->File() == file.string()) opened = w;
      } else if (!ebook && std::string(w->Title()) == "Listi: Audiobooks") {
        auto *status = dynamic_cast<BStringView *>(w->FindView("spoken status"));
        if (status && std::string(status->Text()).find(file.string()) != std::string::npos)
          opened = w;
      }
    }
    return opened != nullptr;
  });
  Check(opened->Lock(), "close book window");
  opened->Quit();
}

void OtherChoices(BWindow *dialog, const fs::path &folder, const std::string &action,
                  const std::string &initial) {
  {
    BAutolock lock(dialog);
    const bool audio = folder.filename() == "audio" && action != "foreign";
    for (const char *label : {"Music", "Podcast", "Audiobook", "Video"}) {
      const bool eligible = std::string(label) == "Video" ? action == "Video" : audio;
      // A product may disable the no-op choice for the already saved type.
      if (label != initial)
        Check(Button(*dialog, ("media " + std::string(label)).c_str())->IsEnabled() == eligible,
              std::string("incorrect availability: ") + label);
    }
    const bool known = initial != "None" && initial != "Unrecognized";
    Check(Button(*dialog, "media remove")->IsEnabled() == known, "remove limited to known marker");
    if (action != "inspect" && action != "mixed" && action != "foreign") {
      const auto control = "media " + action;
      auto *button = Button(*dialog, control.c_str());
      Check(button->IsEnabled() && button->Invoke() == B_OK, "explicit label choice");
    }
  }
  const bool changed = action != "inspect" && action != "mixed" && action != "foreign";
  if (changed) {
    Wait("label refreshed after write", [&] {
      BAutolock lock(dialog);
      return SavedType(*dialog, action == "remove" ? "None" : action);
    });
  }
}

void Ui(const fs::path &folder, const std::string &action, const std::string &initial) {
  const auto media = folder / "voice.mp4";
  auto *receiver = new OpenReceiver(media);
  receiver->Run();
  Preferences prefs;
  const bool reopen = initial == "Music" && (action == "Podcast" || action == "remove");
  const auto leftFolder = reopen && action == "remove" ? folder.parent_path() : folder;
  prefs.SetPaneMode(0, 0);
  prefs.SetPaneMode(1, 0);
  auto *browser = CreateMainWindow(prefs, BMessenger(receiver), {}, false, {}, false);
  auto *left = dynamic_cast<PanelTools *>(browser->FindView("first panel tools"));
  auto *right = dynamic_cast<PanelTools *>(browser->FindView("second panel tools"));
  Check(left && right, "dual panel fixture");
  auto &pane = (reopen ? right : left)->Files();
  if (reopen) left->Files().Navigate(leftFolder.c_str());
  pane.Navigate(folder.c_str());
  browser->Show();
  Wait("Files menu for loaded folder", [&] {
    BAutolock lock(browser);
    if (pane.IsScanning() || !pane.LocationValid() || pane.Path() != folder) return false;
    if (action.rfind("book-", 0) == 0) {
      auto *hint = pane.FindView("media folder hint");
      Check(hint && hint->IsHidden() && pane.MediaHintRevision() < 0,
            "book folders do not produce an unsolicited suggestion");
    }
    pane.FocusList();
    browser->MenusBeginning();
    if (reopen && !pane.IsSource()) return false;
    auto *menu = dynamic_cast<BMenuBar *>(browser->FindView("menu"));
    auto *item = menu->FindItem(kInspectMediaFolder);
    Check(item && std::string(item->Label()) == "Media type of current folder…", "folder menu label");
    return item->IsEnabled() && static_cast<BInvoker *>(item)->Invoke() == B_OK;
  });
  BWindow *dialog = nullptr;
  Wait("ordinary folder label dialog", [&] {
    for (int32 i = 0; i < be_app->CountWindows(); ++i) {
      auto *w = be_app->WindowAt(i);
      if (!w) continue;
      BAutolock lock(w);
      if (lock.IsLocked() && std::string(w->Title()) == "Folder media type") {
        dialog = w;
        return true;
      }
    }
    return false;
  });
  Wait("visible saved label from freshly opened folder", [&] {
    BAutolock lock(dialog);
    return SavedType(*dialog, initial);
  });
  if (reopen) {
    // Podcast: identical folders; remove: a different folder on the left.
    Wait("left panel took focus after inspection of the right panel", [&] {
      BAutolock lock(browser);
      auto &other = left->Files();
      if (other.IsScanning() || !other.LocationValid() || other.Path() != leftFolder) return false;
      other.FocusList();
      browser->MenusBeginning();
      return other.FileListContains(browser->CurrentFocus()) && other.IsSource() && !pane.IsSource();
    });
    {
      BAutolock lock(dialog);
      auto *open = Button(*dialog, "media open");
      Check(open->IsEnabled() && std::string(open->Label()) == "Open album panel" &&
            open->Invoke() == B_OK, "open persisted Music type");
    }
    Wait("album opened on the original right panel", [&] {
      BAutolock lock(browser);
      Check(left->Current() == PanelPage::Files, "left panel must stay in Files");
      return right->Current() == PanelPage::Album && pane.Path() == folder &&
             right->FindView("album tracks") != nullptr;
    });
    BAutolock lock(browser);
    Check(right->CloseCurrent(), "close album page, not browser");
  }
  if (action.rfind("book-", 0) == 0)
    BookChoice(*dialog, folder, action, initial);
  else
    OtherChoices(dialog, folder, action, initial);
  Check(dialog->Lock(), "close label dialog");
  dialog->Quit();
  if (action == "Music") {
    // Saving the label changes the folder, so the panel rescans it; check the file only after that.
    Wait("folder rescanned after the label was saved", [&] {
      BAutolock lock(browser);
      if (pane.IsScanning() || !pane.LocationValid() || pane.Path() != folder) return false;
      Check(pane.MatchPattern("voice.mp4", true) == 1, "focus ordinary media file");
      return true;
    });
    BAutolock lock(browser);
    auto *list = dynamic_cast<BColumnListView *>(pane.FindView("files"));
    Check(list && list->FocusRow(), "native list focus");
    list->ItemInvoked(); // Haiku's row double-click dispatch
  }
  if (action == "Music") Wait("row invocation still requests normal file open", [&] {
    return receiver->seen.load();
  });
  Check(browser->Lock(), "close browser");
  browser->Quit();
  Check(receiver->Lock(), "close observer");
  receiver->Quit();
  std::cout << "PASS Files menu: " << folder << ", " << initial << " / " << action << '\n';
}
}

int main(int argc, char **argv) {
  try {
    Check(argc >= 3, "expected test folder and phase");
    const bool stale = std::string(argv[2]) == "stale";
    settings = (stale ? fs::path(argv[1]) : fs::path(argv[1]).parent_path())/"settings";
    fs::create_directories(settings);
    BApplication app("application/x-vnd.Listi-MediaFolderKindTest");
    if (stale) ChangedOrUnsupported(argv[1]);
    else {
      Check(argc == 4, "expected previously saved type");
      Ui(argv[1], argv[2], argv[3]);
    }
  } catch (const std::exception &error) {
    std::cerr << "FAIL " << error.what() << std::endl;
    return 1;
  }
  return 0;
}
