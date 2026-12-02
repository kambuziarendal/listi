// SPDX-License-Identifier: MIT
#include "ApplicationServices.h"
#include "PlaybackPolicy.h"
#include <Roster.h>
#include <filesystem>
#include "PackageOpen.h"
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

static sem_id defaultLaunch;
static entry_ref openedDocument;
extern "C" status_t __wrap__ZNK7BRoster6LaunchEPK9entry_refPK8BMessagePi(
    const BRoster*, const entry_ref* document, const BMessage* initial, team_id*) {
  assert(document && !initial);
  openedDocument = *document;
  release_sem(defaultLaunch);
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
  delete_sem(defaultLaunch);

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
