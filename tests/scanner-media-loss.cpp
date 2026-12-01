// SPDX-License-Identifier: MIT
#include "Common.h"
#include "DirectoryScanner.h"
#include "UnavailableVolume.h"
#include <Application.h>
#include <atomic>
#include <stdexcept>
#include <cstring>
#include <dirent.h>
#include <fstream>
#include <fs_info.h>
#include <iostream>
#include <sys/stat.h>
using namespace Listi;

namespace {
// A real mounted scratch filesystem is healthy throughout. Only the scanner's
// return values are substituted, not those of the driver or the kernel.
dev_t device;
std::string folder;
const char *mode;
int injected;
std::atomic<bool> returnedHardError{false};
std::atomic<int> callsAfterError{0};
std::atomic<thread_id> reader{-1};

bool Reading() { return reader.load() == find_thread(nullptr); }
void ObserveLookup() {
  if (Reading() && returnedHardError)
    ++callsAfterError;
}

class Receiver : public BLooper {
public:
  sem_id complete = create_sem(0, "scanner result");
  std::string error, warning;
  int64 rows = -1;
  ~Receiver() { delete_sem(complete); }
  void MessageReceived(BMessage *message) override {
    if (message->what == kScanDone) {
      error = message->GetString("error", "");
      warning = message->GetString("inspectionWarning", "");
      rows = message->GetInt64("rowTotal", -1);
      release_sem(complete);
    } else if (message->what != kRows)
      BLooper::MessageReceived(message);
  }
};
}

extern "C" int __real_fs_stat_dev(dev_t, fs_info *);
extern "C" int __wrap_fs_stat_dev(dev_t dev, fs_info *info) {
  const int result = __real_fs_stat_dev(dev, info);
  if (!result && dev == device)
    info->flags |= B_FS_IS_REMOVABLE;
  return result;
}
extern "C" DIR *__real_opendir(const char *);
extern "C" DIR *__wrap_opendir(const char *path) {
  if (folder == path)
    reader = find_thread(nullptr);
  ObserveLookup();
  return __real_opendir(path);
}
extern "C" dirent *__real_readdir(DIR *);
extern "C" dirent *__wrap_readdir(DIR *dir) {
  ObserveLookup();
  if (Reading() && !strcmp(mode, "readdir") && injected) {
    returnedHardError = true;
    errno = injected;
    return nullptr;
  }
  return __real_readdir(dir);
}
extern "C" int __real_fstatat(int, const char *, struct stat *, int);
extern "C" int __wrap_fstatat(int fd, const char *name, struct stat *st, int flags) {
  ObserveLookup();
  if (Reading() && !strcmp(mode, "row") && !strcmp(name, "entry") && injected) {
    returnedHardError = injected == EIO;
    errno = injected;
    return -1;
  }
  return __real_fstatat(fd, name, st, flags);
}
extern "C" int __real_stat(const char *, struct stat *);
extern "C" int __wrap_stat(const char *path, struct stat *st) {
  ObserveLookup();
  return __real_stat(path, st);
}
extern "C" char *__real_realpath(const char *, char *);
extern "C" char *__wrap_realpath(const char *path, char *buf) {
  ObserveLookup();
  return __real_realpath(path, buf);
}

#define CHECK(condition) do { if (!(condition)) throw std::runtime_error(#condition); } while (false)

int main(int argc, char **argv) try {
  CHECK(argc == 2);
  mode = argv[1];
  CHECK(!strcmp(mode, "row") || !strcmp(mode, "readdir"));
  BApplication app("application/x-vnd.Listi-Scanner-Media-QA");
  const char *root = getenv("LISTI_TEST_MOUNT_ROOT");
  CHECK(root);
  char canonical[PATH_MAX];
  CHECK(realpath(root, canonical));
  std::string mount(canonical);
  folder = mount + "/scan-" + mode;
  CHECK(!mkdir(folder.c_str(), 0700));
  CHECK(std::ofstream(folder + "/entry") << "ordinary data");
  struct stat st;
  CHECK(!stat(folder.c_str(), &st));
  device = st.st_dev;
  CHECK(!stat("/boot/home", &st) && st.st_dev != device);
  auto *receiver = new Receiver;
  receiver->Run();
  auto serial = std::make_shared<std::atomic<int64>>(0);
  auto *scanner = CreateDirectoryScanner(BMessenger(receiver), serial);
  scanner->Run();
  auto scan = [&](const std::string &path) {
    BMessage request(kScan);
    request.AddString("path", path.c_str());
    request.AddInt64("serial", ++*serial);
    request.AddBool("icons", false);
    scanner->PostMessage(&request);
    CHECK(acquire_sem_etc(receiver->complete, 1, B_RELATIVE_TIMEOUT, 5000000) == B_OK);
  };
  if (!strcmp(mode, "row")) {
    for (int ordinary : {EACCES, ENOENT, 0}) {
      injected = ordinary;
      scan(folder);
      CHECK(!InterruptedVolumes().ContainsDevice(device) && receiver->error.empty());
      CHECK((!receiver->warning.empty()) == (ordinary == EACCES));
      CHECK(receiver->rows == (ordinary ? 1 : 2)); // includes parent row
    }
  }
  injected = EIO;
  scan(folder);
  CHECK(returnedHardError && callsAfterError == 0);
  CHECK(InterruptedVolumes().ContainsDevice(device) && InterruptedVolumes().Contains(mount));
  CHECK(receiver->error == kUnavailableVolumeText && receiver->rows == -1);
  scan(folder);
  CHECK(receiver->error == kUnavailableVolumeText && callsAfterError == 0);
  reader = -1;
  injected = 0;
  scan("/boot/home");
  CHECK(receiver->error.empty() && receiver->rows > 0);
  if (scanner->Lock()) scanner->Quit();
  if (receiver->Lock()) receiver->Quit();
  std::cout << "PASS " << mode << " hard error: mount latched, no lookup after error "
               "or on repeat scan; other volume still lists." << std::endl;
} catch (const std::exception &failure) {
  std::cerr << "FAIL scanner-media-loss: " << failure.what() << std::endl;
  return 1;
}
