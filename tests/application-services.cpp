// SPDX-License-Identifier: MIT
#include "ApplicationServices.h"
#include "PackageOpen.h"
#include "OpenWith.h"
#include <NodeInfo.h>
#include "PlaybackPolicy.h"
#include <Roster.h>
#include <filesystem>
#include <fstream>
#include "Common.h"
#include "SavedSearches.h"
#include <Application.h>
#include <OS.h>
#include "SavedPlaces.h"
#include <FindDirectory.h>
#include <Path.h>
#include <atomic>
#include <cassert>
#include <cerrno>
#include <cstdlib>
#include <sys/stat.h>
#include <unistd.h>
#include <string>

namespace {
char settings[] = "/tmp/listi-navigation-XXXXXX";
std::atomic<bool> failDirectorySync{false};
}

static std::atomic<sem_id> defaultLaunch{-1};
static entry_ref openedDocument;
extern "C" status_t __real__ZNK7BRoster6LaunchEPK9entry_refPK8BMessagePi(
    const BRoster*, const entry_ref*, const BMessage*, team_id*);
extern "C" status_t __wrap__ZNK7BRoster6LaunchEPK9entry_refPK8BMessagePi(
    const BRoster* roster, const entry_ref* document, const BMessage* initial, team_id* team) {
  const sem_id observed = defaultLaunch.load();
  if (observed < B_OK)
    return __real__ZNK7BRoster6LaunchEPK9entry_refPK8BMessagePi(roster, document, initial, team);
  assert(document && !initial);
  openedDocument = *document;
  release_sem(observed);
  return B_OK;
}

extern "C" status_t __real__Z14find_directory15directory_whichP5BPathbP7BVolume(
    directory_which, BPath *, bool, BVolume *);
extern "C" status_t __wrap__Z14find_directory15directory_whichP5BPathbP7BVolume(
    directory_which which, BPath *path, bool create, BVolume *volume) {
  if (which == B_USER_SETTINGS_DIRECTORY)
    return path->SetTo(settings);
  return __real__Z14find_directory15directory_whichP5BPathbP7BVolume(which, path, create, volume);
}
extern "C" int __real_fsync(int);
extern "C" int __wrap_fsync(int fd) {
  struct stat st;
  if (failDirectorySync && fstat(fd, &st) == 0 && S_ISDIR(st.st_mode)) {
    errno = EIO;
    return -1;
  }
  return __real_fsync(fd);
}

class Receiver : public BLooper {
public:
  Receiver() : BLooper("service test replies") { assert(ready >= B_OK); }
  ~Receiver() override { delete_sem(ready); }

  void MessageReceived(BMessage *message) override {
    last = *message;
    release_sem(ready);
  }

  BMessage Next() {
    assert(acquire_sem_etc(ready, 1, B_RELATIVE_TIMEOUT, 5000000) == B_OK);
    assert(Lock());
    BMessage reply(last);
    Unlock();
    return reply;
  }

private:
  sem_id ready = create_sem(0, "service reply");
  BMessage last;
};

static void CheckPackageOpen() {
  using namespace Listi;
  const std::string archive = Join(settings, "bundle.ar");
  const std::string bytes = "!<arch>\n"
      "Test.HPKG/      0           0     0     100755  4         `\nhpkg";
  std::ofstream(archive, std::ios::binary) << bytes;
  const auto root = OpenArchive(archive);
  assert(!root.empty());
  std::string version;
  ListArchiveView(ParseLocation(root), {}, version);
  const auto member = ChildLocation(root, "Test.HPKG");
  assert(IsPackageDocument(member) && !IsPackageDocument(archive));
  assert(!IsPackageDocument("sftp://host/Test.hpkg"));
  const auto local = Join(settings, "local.hpkg");
  assert(IsPackageDocument(local));

  std::string staged;
  OpenArchivedPackage(member, version, [&](const std::string &file) { staged = file; });
  struct stat info;
  assert(Leaf(staged) == "Test.HPKG" && !stat(staged.c_str(), &info));
  assert(S_ISREG(info.st_mode) && (info.st_mode & 0777) == 0600);
  const auto folder = ParentLocation(staged);
  assert(!stat(folder.c_str(), &info) && (info.st_mode & 0777) == 0700);
  std::string contents;
  std::ifstream(staged, std::ios::binary) >> contents;
  assert(contents == "hpkg");
  assert(unlink(staged.c_str()) == 0 && rmdir(folder.c_str()) == 0);

  try {
    OpenArchivedPackage(member, version, [&](const std::string &file) {
      staged = file;
      throw std::runtime_error("viewer unavailable");
    });
    assert(false);
  } catch (const std::runtime_error &e) {
    assert(std::string(e.what()) == "viewer unavailable");
    assert(access(ParentLocation(staged).c_str(), F_OK) != 0 && errno == ENOENT);
  }
  try {
    OpenArchivedPackage(member, version + "stale", [](const std::string &) { assert(false); });
    assert(false);
  } catch (const std::runtime_error &) {}
  assert(unlink(archive.c_str()) == 0);
}

int main() {
  assert(mkdtemp(settings));
  BApplication app("application/x-vnd.Listi-ApplicationServicesTest");
  CheckPackageOpen();
  auto *notices = new Receiver;
  auto *pane = new Receiver;
  notices->Run();
  pane->Run();
  auto *worker = CreateApplicationServices(BMessenger(notices), false);
  worker->Run();

  // Same kOpenPaths request as ordinary row invocation: give the document,
  // not a Listi/player executable, to the system roster under either policy.
  defaultLaunch = create_sem(0, "default media launch");
  assert(defaultLaunch >= B_OK);
  for (bool enabled : {false, true}) {
    Listi::embeddedPlaybackEnabled = enabled;
    for (const char* name : {"tests/folder-motion.mp4", "tests/spoken-playback-vorbis.ogg"}) {
      const auto path = std::filesystem::canonical(name);
      entry_ref expected;
      assert(get_ref_for_path(path.c_str(), &expected) == B_OK);
      BMessage invoke(kOpenPaths);
      invoke.AddString("path", path.c_str());
      invoke.AddMessenger("pane", BMessenger(pane));
      assert(worker->PostMessage(&invoke) == B_OK);
      assert(acquire_sem_etc(defaultLaunch, 1, B_RELATIVE_TIMEOUT, 5000000) == B_OK);
      assert(openedDocument == expected);
    }
  }
  // A shortcut to a real executable reaches the normal roster boundary.
  // The wrapper records the resolved ref instead of starting another app.
  app_info running;
  assert(app.GetAppInfo(&running) == B_OK);
  BPath executable(&running.ref);
  assert(executable.InitCheck() == B_OK);
  const auto link = Listi::Join(settings, "app shortcut");
  assert(symlink(executable.Path(), link.c_str()) == 0);
  BMessage shortcut(kOpenPaths);
  shortcut.AddString("path", link.c_str());
  shortcut.AddMessenger("pane", BMessenger(pane));
  assert(worker->PostMessage(&shortcut) == B_OK);
  assert(acquire_sem_etc(defaultLaunch, 1, B_RELATIVE_TIMEOUT, 5000000) == B_OK);
  assert(openedDocument == running.ref);
  assert(unlink(link.c_str()) == 0);

  assert(symlink("missing executable", link.c_str()) == 0);
  assert(worker->PostMessage(&shortcut) == B_OK);
  const auto broken = notices->Next();
  assert(broken.what == kServiceError);
  const std::string reason = broken.GetString("error", "");
  assert(reason.find("Cannot resolve symbolic link") != std::string::npos &&
         reason.find(link) != std::string::npos);
  assert(unlink(link.c_str()) == 0);

  // A symlink encountered as a member of an actual archive set stays invalid.
  const auto first = Listi::Join(settings, "parts.7z.001");
  const auto second = Listi::Join(settings, "parts.7z.002");
  std::ofstream(first) << "part";
  assert(symlink(executable.Path(), second.c_str()) == 0);
  BMessage multipart(kOpenPaths);
  multipart.AddString("path", first.c_str());
  multipart.AddMessenger("pane", BMessenger(pane));
  assert(worker->PostMessage(&multipart) == B_OK);
  const auto unsafe = notices->Next();
  assert(unsafe.what == kServiceError);
  assert(std::string(unsafe.GetString("error", "")) ==
         "Archive part is missing or is not a regular file: " + second);
  assert(unlink(second.c_str()) == 0 && unlink(first.c_str()) == 0);
  assert(acquire_sem_etc(defaultLaunch, 1, B_RELATIVE_TIMEOUT, 0) != B_OK);
  delete_sem(defaultLaunch.exchange(-1));

  // Ordinary native opening must not copy or launch an archive entry.
  BMessage open(kOpenPaths);
  open.AddString("path", "archive:///Arkiv%20%C3%A6%C3%B8%C3%A5.zip!/tekst%20%C3%A6%C3%B8%C3%A5");
  open.AddMessenger("origin", BMessenger(pane));
  open.AddInt64("openRequest", 42);
  assert(worker->PostMessage(&open) == B_OK);
  const auto guidance = pane->Next();
  const char *archiveNotice =
      "\"tekst æøå\" is inside \"Arkiv æøå.zip\". Copy the file to a local folder, then open the copy.";
  assert(guidance.what == kOpenGuidance && guidance.GetInt64("openRequest", 0) == 42);
  assert(std::string(guidance.GetString("text", "")) == archiveNotice);

  // A missing origin still returns the actionable notice through the service fallback.
  open.RemoveName("origin");
  assert(worker->PostMessage(&open) == B_OK);
  const auto fallback = notices->Next();
  assert(fallback.what == kServiceError &&
         std::string(fallback.GetString("error", "")) == archiveNotice);

  BMessage remote(kOpenPaths);
  remote.AddString("mode", "edit");
  remote.AddString("path", "sftp://example.invalid/entry.txt");
  assert(worker->PostMessage(&remote) == B_OK);
  const auto network = notices->Next();
  assert(network.what == kServiceError &&
         std::string(network.GetString("error", "")).find("Remote edits are not uploaded automatically.") !=
             std::string::npos);

  // Both UI entry points must reach the verified archive-package opener.
  for (const char *mode : {"open", "system"}) {
    BMessage package(kOpenPaths);
    package.AddString("mode", mode);
    package.AddString("path", "archive:///synthetic.ar!/test.hpkg");
    assert(worker->PostMessage(&package) == B_OK);
    auto rejected = notices->Next();
    assert(rejected.what == kServiceError);
    assert(std::string(rejected.GetString("error", "")) ==
           "Reload the archive and select the package again.");
  }

  // Binary content named .txt must not be sent to a text handler, even with FAT-style mode bits.
  const std::string marked = Listi::Join(settings, "New file æøå.txt");
  std::ofstream(marked, std::ios::binary).write("not text\0\x01", 10);
  assert(chmod(marked.c_str(), 0755) == 0);
  for (const char *mode : {"open", "system"}) {
    BMessage request(kOpenPaths);
    request.AddString("mode", mode);
    request.AddString("path", marked.c_str());
    assert(worker->PostMessage(&request) == B_OK);
    const auto result = notices->Next();
    const std::string message = result.GetString("error", "");
    assert(result.what == kServiceError &&
           message.find(marked) != std::string::npos);
    assert(message.find("system application") != std::string::npos &&
           message.find("Open with...") != std::string::npos &&
           message.find("Edit in external editor") != std::string::npos);
  }
  struct stat after;
  assert(stat(marked.c_str(), &after) == 0 && (after.st_mode & 0777) == 0755);
  assert(unlink(marked.c_str()) == 0);

  // A missing per-file preference must not silently open a different
  // application. Revalidation also rejects a changed file after native open.
  const std::string document = Listi::Join(settings, "document.txt");
  std::ofstream(document) << "A confirmed text document.";
  BNode documentNode(document.c_str());
  BNodeInfo documentInfo(&documentNode);
  assert(documentInfo.SetType("text/plain") == B_OK);
  assert(documentInfo.SetPreferredApp("application/x-vnd.Listi-Missing5033") ==
         B_OK);
  entry_ref original;
  struct stat originalStat;
  assert(get_ref_for_path(document.c_str(), &original) == B_OK);
  assert(lstat(document.c_str(), &originalStat) == 0);
  // Native MIME sniffing can update attributes on first open without changing data.
  assert(documentInfo.SetType("text/plain") == B_OK);
  try {
    Listi::OpenWithSession(document).LaunchPreferredText(original,
                                                         originalStat);
    assert(false);
  } catch (const std::exception &e) {
    assert(std::string(e.what()).find("assigned document application") !=
           std::string::npos);
  }
  // A stock FAT volume reports a generic type for extensionless entries.
  // The copied BFS attribute must not hide confirmed text or override the
  // file's explicitly unavailable handler. The chooser must stay generic.
  const auto fatText = Listi::Join(settings, "New file");
  std::ofstream(fatText) << "Text written by an editor.";
  BNode fatNode(fatText.c_str());
  BNodeInfo fatInfo(&fatNode);
  assert(fatInfo.SetType("application/octet-stream") == B_OK);
  assert(fatInfo.SetPreferredApp("application/x-vnd.Listi-Missing5033") == B_OK);
  entry_ref fatRef;
  struct stat fatStat;
  assert(get_ref_for_path(fatText.c_str(), &fatRef) == B_OK);
  assert(lstat(fatText.c_str(), &fatStat) == 0);
  Listi::OpenWithSession fatDocument(fatText);
  assert(!fatDocument.Inspect().CanSetTypeDefault());
  try {
    fatDocument.LaunchPreferredText(fatRef, fatStat);
    assert(false);
  } catch (const std::exception &e) {
    assert(std::string(e.what()).find("assigned document application") !=
           std::string::npos);
  }
  assert(fatInfo.SetType("application/pdf") == B_OK);
  assert(lstat(fatText.c_str(), &fatStat) == 0);
  assert(!Listi::OpenWithSession(fatText).LaunchPreferredText(fatRef, fatStat));
  assert(fatInfo.SetType("application/octet-stream") == B_OK);
  for (const std::string &payload : {std::string(), std::string("#!test"),
                                     std::string("a\0b", 3)}) {
    std::ofstream(fatText, std::ios::binary) << payload;
    assert(lstat(fatText.c_str(), &fatStat) == 0);
    assert(!Listi::OpenWithSession(fatText).LaunchPreferredText(fatRef, fatStat));
  }
  assert(unlink(fatText.c_str()) == 0);
  std::ofstream(document, std::ios::app) << "Changed.";
  try {
    Listi::OpenWithSession(document).LaunchPreferredText(original,
                                                         originalStat);
    assert(false);
  } catch (const std::exception &e) {
    assert(std::string(e.what()).find("changed") != std::string::npos);
  }
  assert(unlink(document.c_str()) == 0);

  // Even a rejected image probe answers the requesting pane with its token.
  BMessage probe(kImageDropProbe);
  probe.AddMessenger("replyTo", BMessenger(pane));
  probe.AddInt64("request", 42);
  assert(worker->PostMessage(&probe) == B_OK);
  const auto reply = pane->Next();
  assert(reply.what == kImageDropOutputs && reply.GetInt64("request", -1) == 42);
  assert(reply.GetString("error", "")[0] != '\0');

  // Reject an invalid format before touching settings, echoing this attempt's ID.
  BMessage save(kSaveSearches);
  save.AddInt32("version", -1);
  save.AddInt64("revision", 4);
  save.AddInt64("serial", 12);
  assert(worker->PostMessage(&save) == B_OK);
  const auto rejected = notices->Next();
  assert(rejected.what == kSearchesSaved && rejected.HasString("error"));
  assert(rejected.GetInt64("revision", -1) == 4 && rejected.GetInt64("serial", -1) == 12);

  for (const auto kind : {uint32(kSavePlaces), kSaveSearches}) {
    BMessage request(kind), edit;
    edit.AddString("name", "Work");
    edit.AddInt32("action", 0);
    edit.AddString("path", "/work");
    edit.AddString("root", "/work");
    edit.AddString("expression", "note");
    request.AddMessage("edit", &edit);
    failDirectorySync = true;
    assert(worker->PostMessage(&request) == B_OK);
    auto result = notices->Next();
    failDirectorySync = false;
    BMessage snapshot;
    assert(result.FindMessage("snapshot", &snapshot) == B_OK);
    assert(std::string(result.GetString("error", "")).find("were replaced") != std::string::npos);
    if (kind == kSavePlaces)
      assert(Listi::SavedPlaces::FromMessage(snapshot).Find("/work"));
    else
      assert(Listi::SavedSearches::FromMessage(snapshot).Find("Work"));

    // Retrying the same add is a conflict, not a second insertion.
    assert(worker->PostMessage(&request) == B_OK);
    result = notices->Next();
    assert(result.HasString("error") && !result.HasMessage("snapshot"));
    assert(unlink(SettingsPath(kind == kSavePlaces ? "Lister_places" : "Lister_searches").String()) == 0);
  }
  // Verified package copies may leave an empty recovery inventory.
  const auto inventory = Listi::Join(settings, "Listi-recovery");
  assert(rmdir(inventory.c_str()) == 0 || errno == ENOENT);
  assert(rmdir(settings) == 0);

  const auto stop = [](BLooper *looper) {
    assert(looper->Lock());
    looper->Quit();
  };
  stop(worker);
  stop(pane);
  stop(notices);
}
