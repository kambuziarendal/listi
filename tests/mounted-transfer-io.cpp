// SPDX-License-Identifier: MIT
// Mock only application-visible replies on two healthy, disposable volumes.
#include "FileOperation.h"
#include "UnavailableVolume.h"
#include <cstdarg>
#include <cstring>
#include <filesystem>
#include <fcntl.h>
#include <fstream>
#include <fs_info.h>
#include <iostream>
#include <sys/wait.h>
#include <unistd.h>

namespace fs = std::filesystem;
using namespace Listi;
namespace {
enum Trial { ReadError, FinalStatError, DirectorySyncError, Denied, Missing, LocalReadError, Healthy };
Trial trial;
dev_t watched = -1, inputDevice = -1;
ino_t firstInput = -1, outDirectory = -1;
int finalFD = -1;
bool active = false, delivered = false;
int laterProbes = 0, postFailureInfo = 0;
std::string secondSource;

void Require(bool ok, const std::string &message) {
  if (!ok)
    throw std::runtime_error(message);
}
void Fault(int code) { delivered = true; errno = code; }
std::string ReadAll(const fs::path &p) {
  std::ifstream file(p);
  return {std::istreambuf_iterator<char>(file), {}};
}
struct stat Identity(const fs::path &p) {
  struct stat s;
  Require(stat(p.c_str(), &s) == 0, "identify fixture");
  return s;
}
fs::path Fresh(const fs::path &folder) {
  std::string p = (folder / "listi-transfer-io-XXXXXX").string();
  Require(mkdtemp(p.data()) != nullptr, "create disposable folder");
  return fs::canonical(p);
}
}
extern "C" int __real_fs_stat_dev(dev_t, fs_info *);
extern "C" int __wrap_fs_stat_dev(dev_t device, fs_info *info) {
  if (active && delivered && device == watched)
    ++postFailureInfo;
  int rc = __real_fs_stat_dev(device, info);
  if (!rc && device == watched) {
    strcpy(info->fsh_name, "userlandfs");
    strcpy(info->volume_name, "fuse-exfat Volume");
    info->device_name[0] = '\0';
    info->flags &= ~(B_FS_IS_REMOVABLE | B_FS_HAS_ATTR);
  }
  return rc;
}
extern "C" int __real_openat(int, const char *, int, ...);
extern "C" int __wrap_openat(int dir, const char *name, int flags, ...) {
  if (active && delivered && !strcmp(name, "second"))
    ++laterProbes;
  if (!(flags & O_CREAT))
    return __real_openat(dir, name, flags);
  va_list ap;
  va_start(ap, flags);
  int mode = va_arg(ap, int);
  va_end(ap);
  const bool first = active && (flags & O_EXCL) && !strcmp(name, "first");
  if (first && !delivered && (trial == Denied || trial == Missing)) {
    Fault(trial == Denied ? EACCES : ENOENT);
    return -1;
  }
  int fd = __real_openat(dir, name, flags, mode);
  if (first)
    finalFD = fd;
  return fd;
}
extern "C" int __real_lstat(const char *, struct stat *);
extern "C" int __wrap_lstat(const char *path, struct stat *st) {
  if (active && delivered && secondSource == path)
    ++laterProbes;
  return __real_lstat(path, st);
}
extern "C" int __real_fstat(int, struct stat *);
extern "C" int __wrap_fstat(int fd, struct stat *st) {
  if (active && !delivered && trial == FinalStatError && fd >= 0 && fd == finalFD) {
    Fault(EIO);
    return -1;
  }
  return __real_fstat(fd, st);
}
extern "C" int __real_fsync(int);
extern "C" int __wrap_fsync(int fd) {
  struct stat s;
  if (active && !delivered && trial == DirectorySyncError && finalFD >= 0 &&
      !__real_fstat(fd, &s) && s.st_dev == watched && s.st_ino == outDirectory) {
    Fault(EIO);
    return -1;
  }
  return __real_fsync(fd);
}
extern "C" ssize_t __real_read(int, void *, size_t);
extern "C" ssize_t __wrap_read(int fd, void *bytes, size_t count) {
  struct stat s;
  if (active && !delivered && (trial == ReadError || trial == LocalReadError) &&
      !__real_fstat(fd, &s) && s.st_dev == inputDevice && s.st_ino == firstInput) {
    Fault(EIO);
    return -1;
  }
  return __real_read(fd, bytes, count);
}

namespace {
void Case(Trial mode, const fs::path &mount) {
  trial = mode;
  const auto local = Fresh("/boot/home"), mounted = Fresh(mount);
  const bool readSide = trial == ReadError;
  const auto in = readSide ? mounted : local;
  const auto out = readSide ? local : mounted;
  const auto first = in / "first", second = in / "second";
  std::ofstream(first) << "first original";
  std::ofstream(second) << "second original";
  std::ofstream(out / "witness") << "unchanged";
  watched = Identity(mounted).st_dev;
  const auto other = Identity(local).st_dev;
  Require(other != watched, "fixture must be a distinct writable volume");
  outDirectory = Identity(out).st_ino;
  firstInput = Identity(first).st_ino;
  inputDevice = Identity(first).st_dev;
  secondSource = second.string();
  const bool hard = mode == ReadError || mode == FinalStatError || mode == DirectorySyncError;
  active = true;
  Job job{mode == FinalStatError ? Action::Move : Action::Copy, {first, second}, out};
  auto result = Run(job, {});
  active = false;
  Require(delivered == (mode != Healthy), "specified userspace response was observed");
  Require(ReadAll(out / "witness") == "unchanged" &&
          ReadAll(first) == "first original" && ReadAll(second) == "second original",
          "source and unrelated witness intact");
  if (hard) {
    Require(result.errors.size() == 1 && result.completed == 0 &&
            result.interruptedCopyFolder == mount && !fs::exists(out / "second") &&
            laterProbes == 0 && postFailureInfo == 0,
            "hard error: stopped remaining selection, no later path/volume probes: completed=" +
            std::to_string(result.completed) + " errors=" + std::to_string(result.errors.size()) +
            " folder=" + result.interruptedCopyFolder + " probes=" + std::to_string(laterProbes) +
            "/" + std::to_string(postFailureInfo));
    auto &registry = InterruptedVolumes();
    Require(registry.Contains(mounted.string()) && registry.ContainsDevice(watched) &&
            !registry.Contains(local.string()) && !registry.ContainsDevice(other),
            "only returning mount root and device ID blocked");
    if (mode == DirectorySyncError) {
      const auto &row = result.outcomes.front();
      Require(row.status == "published-flush-failed" && !result.firstUnconfirmedStage.empty() &&
              row.detail.find(result.firstUnconfirmedStage) != std::string::npos &&
              ReadAll(out/"first") == "first original", "flush failure preserves recovery receipt");
    }
    if (mode == FinalStatError)
      Require(fs::is_regular_file(out/"first") && fs::file_size(out/"first") == 0 &&
              !result.firstUnconfirmedStage.empty() &&
              ReadAll(result.firstUnconfirmedStage) == "first original",
              "partial publication retains exact recovery stage");
    const auto independent = local / "independent", target = local / "ordinary";
    fs::create_directory(target);
    std::ofstream(independent) << "new independent bytes";
    auto healthy = Run({Action::Copy, {independent}, target}, {});
    Require(healthy.completed == 1 && healthy.errors.empty() &&
            ReadAll(target / "independent") == "new independent bytes",
            "new copy on unrelated volume works");
    active = true;
    const auto blocked = Run(job, {});
    active = false;
    Require(!blocked.errors.empty() && !blocked.completed && !postFailureInfo && !laterProbes,
            "repeat rejected before touching the blocked endpoints");
  } else {
    Require(!InterruptedVolumes().ContainsDevice(watched) && result.interruptedCopyFolder.empty() &&
            result.completed == (mode == Healthy ? 2 : 1) &&
            result.errors.size() == (mode == Healthy ? 0u : 1u) &&
            ReadAll(out / "second") == "second original",
            "ordinary errors remain per-entry; unaffected later selection processed");
  }
  std::cout << "PASS trial " << mode << ": " << result.completed << " completed, "
            << result.errors.size() << " errors, interrupted=" << result.interruptedCopyFolder
            << (hard ? ", no suspect reprobe; independent copy passed" : "") << std::endl;
  fs::remove_all(local);
  fs::remove_all(mounted);
}
}
int main() {
  const char *location = getenv("LISTI_TEST_MOUNT_ROOT");
  Require(location != nullptr, "native test needs LISTI_TEST_MOUNT_ROOT");
  const auto mount = fs::canonical(location);
  for (Trial mode : {ReadError, FinalStatError, DirectorySyncError, Denied, Missing, LocalReadError, Healthy}) {
    auto pid = fork(); // fresh process-wide registry for each independent trial
    if (!pid) {
      try { Case(mode, mount); _exit(0); }
      catch (const std::exception &e) { std::cerr << "trial " << mode << ": " << e.what() << std::endl; _exit(1); }
    }
    int status = 0;
    if (pid < 0 || waitpid(pid, &status, 0) != pid || !WIFEXITED(status) || WEXITSTATUS(status))
      return 1;
  }
}
