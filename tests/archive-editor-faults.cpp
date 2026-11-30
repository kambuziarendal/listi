// SPDX-License-Identifier: MIT
#include "ArchiveEditor.h"
#include "ArchiveJobs.h"
#include "VirtualFile.h"
#include <Application.h>
#include <Directory.h>
#include <Entry.h>
#include <Path.h>
#include <cerrno>
#include <cstdarg>
#include <cstring>
#include <dirent.h>
#include <fcntl.h>
#include <filesystem>
#include <fstream>
#include <fs_info.h>
#include <iostream>
#include <sys/stat.h>
#include <unistd.h>
using namespace Listi;
namespace {
enum Fault { None, ArchiveClaim, DirectorySync } fault = None;
std::string archivePath, outputLeaf;
bool injected = false, published = false;
enum class ReserveFault { None, Working, Candidate };
ReserveFault reserveFault = ReserveFault::None;
std::filesystem::path sessionsRoot, activeDirectory;
bool targetCopyExists() {
  namespace fs = std::filesystem;
  if (reserveFault == ReserveFault::Candidate) {
    for (const auto &entry : fs::directory_iterator(activeDirectory)) {
      if (entry.path().filename().string().find("save-") == 0 &&
          fs::exists(entry.path() / "item"))
        return true;
    }
  } else {
    for (const auto &entry : fs::directory_iterator(sessionsRoot)) {
      if (entry.path() == activeDirectory)
        continue;
      if (fs::exists(entry.path() / "work" / "item"))
        return true;
    }
  }
  return false;
}
std::string bytes(const std::string &p) {
  std::ifstream f(p, std::ios::binary);
  return {std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>()};
}
void writeFile(const std::string &p, const std::string &b) {
  std::ofstream f(p, std::ios::binary);
  f << b;
}
void clean(const std::string &p) {
  BDirectory d(p.c_str());
  BEntry e;
  while (d.GetNextEntry(&e, false) == B_OK) {
    struct stat s;
    e.GetStat(&s);
    if (S_ISDIR(s.st_mode)) {
      BPath path;
      e.GetPath(&path);
      clean(path.Path());
    }
    e.Remove();
  }
  rmdir(p.c_str());
}
bool corrupt(const std::string &root) {
  DIR *dir = opendir(root.c_str());
  if (!dir)
    return false;
  bool changed = false;
  while (auto e = readdir(dir)) {
    if (strncmp(e->d_name, ".Listi-archive-stage-", 21))
      continue;
    auto path = Join(Join(root, e->d_name), "updated");
    auto data = bytes(path);
    auto at = data.find("editor corruption probe");
    if (at != std::string::npos) {
      int fd = open(path.c_str(), O_WRONLY);
      if (fd >= 0) {
        changed = pwrite(fd, "X", 1, at) == 1;
        fsync(fd);
        close(fd);
      }
      break;
    }
  }
  closedir(dir);
  return changed;
}
} // namespace
extern "C" int __real_fs_stat_dev(dev_t, fs_info *);
extern "C" int __wrap_fs_stat_dev(dev_t dev, fs_info *info) {
  int result = __real_fs_stat_dev(dev, info);
  if (!result && reserveFault != ReserveFault::None && targetCopyExists()) {
    info->free_blocks = 0;
    injected = true;
  }
  return result;
}
extern "C" int __real_openat(int, const char *, int, ...);
extern "C" int __wrap_openat(int parent, const char *name, int flags, ...) {
  if (!(flags & O_CREAT))
    return __real_openat(parent, name, flags);
  va_list args;
  va_start(args, flags);
  const auto mode = va_arg(args, int);
  va_end(args);
  const bool archive = (flags & O_EXCL) && !outputLeaf.empty() && outputLeaf == name;
  if (archive && !injected && fault == ArchiveClaim) {
    injected = true;
    errno = EIO;
    return -1;
  }
  const int fd = __real_openat(parent, name, flags, mode);
  if (archive && fd >= 0)
    published = true;
  return fd;
}
extern "C" int __real_fsync(int);
extern "C" int __wrap_fsync(int fd) {
  struct stat st;
  if (fault == DirectorySync && published && !injected &&
      !fstat(fd, &st) && S_ISDIR(st.st_mode)) {
    injected = true;
    errno = EIO;
    return -1;
  }
  return __real_fsync(fd);
}
int main() {
  BApplication app("application/x-vnd.Listi-editor-fault-test");
  char pattern[] = "/tmp/Listi-edit-fault-XXXXXX";
  auto made = mkdtemp(pattern);
  if (!made)
    return 2;
  std::string root = made;
  writeFile(root + "/item", "original");
  int checks = 0, failures = 0;
  auto check = [&](bool ok, const std::string &label) {
    ++checks;
    failures += !ok;
    std::cout << (ok ? "PASS " : "FAIL ") << label << std::endl;
  };
  for (int scenario = 0; scenario < 2; ++scenario) {
    fault = None;
    injected = published = false;
    auto job = PrepareArchiveJob(false, {root + "/item"});
    job.archiveFormat = "tar";
    SetArchiveDestination(job, root, "archive" + std::to_string(scenario));
    if (Run(job, {}).completed != 1)
      return 2;
    archivePath = job.destination;
    auto url = OpenArchive(archivePath);
    if (!scenario) {
      const auto sessions = root + "/cancelled-sessions";
      Hooks cancelOpen;
      cancelOpen.proceed = [&] {
        if (std::filesystem::exists(sessions))
          for (const auto &edit : std::filesystem::directory_iterator(sessions))
            if (std::filesystem::exists(edit.path() / "work" / "item"))
              return false;
        return true;
      };
      bool cancelled = false;
      try {
        ArchiveEditSession::Open(ChildLocation(url, "item"), sessions, cancelOpen);
      } catch (const Cancelled &) {
        cancelled = true;
      }
      check(cancelled && std::filesystem::is_empty(sessions),
            "cancelled open removes the unpublished working copy");
    }
    auto session = ArchiveEditSession::Open(ChildLocation(url, "item"),
                                            root + "/sessions");
    const auto journalPath = Join(session->Directory(), "session");
    outputLeaf = "export-" + Leaf(archivePath);
    auto original = bytes(archivePath);
    writeFile(session->WorkingFile(), "editor corruption probe");
    if (!scenario) {
      sessionsRoot = root + "/sessions";
      activeDirectory = session->Directory();
      const auto journal = bytes(journalPath);
      for (auto phase : {ReserveFault::Working, ReserveFault::Candidate}) {
        reserveFault = phase;
        injected = false;
        std::string error;
        try {
          if (phase == ReserveFault::Candidate)
            session->SaveAs(outputLeaf);
          else
            session->StartFresh();
        } catch (const std::exception &e) {
          error = e.what();
        }
        reserveFault = ReserveFault::None;
        const std::string label = phase == ReserveFault::Working ? "working copy" :
                                  "save candidate";
        check(injected && error.find("Not enough free space") != std::string::npos,
              label + " stops at the shared reserve");
        bool clean = true;
        for (const auto &entry : std::filesystem::directory_iterator(sessionsRoot))
          clean &= entry.path() == activeDirectory;
        for (const auto &entry : std::filesystem::directory_iterator(activeDirectory))
          clean &= entry.path().filename().string().find("save-") != 0;
        check(clean && bytes(archivePath) == original && bytes(journalPath) == journal &&
                  bytes(session->WorkingFile()) == "editor corruption probe" &&
                  ArchiveEditSession::Open(ChildLocation(url, "item"), sessionsRoot.string())->Directory()
                      == session->Directory(),
              label + " failure removes partial copies and preserves the recoverable edit");
      }
      injected = false;
    }
    Hooks hooks;
    if (scenario == 0)
      hooks.proceed = [&] {
        if (!injected)
          injected = corrupt(root);
        return true;
      };
    else
      fault = ArchiveClaim;
    std::string error;
    try {
      session->SaveAs(outputLeaf, hooks);
    } catch (const std::exception &e) {
      error = e.what();
    }
    fault = None;
    check(injected && !error.empty(),
          "fault " + std::to_string(scenario) + " is reported");
    check(bytes(session->WorkingFile()) == "editor corruption probe",
          "fault " + std::to_string(scenario) +
              " retains edited working bytes");
    if (scenario == 0)
      check(bytes(archivePath) == original,
            "fault " + std::to_string(scenario) +
                " preserves original archive before commit");
    else
      check(!published && bytes(archivePath) == original &&
                !std::filesystem::exists(Join(root, outputLeaf)),
            "failed exclusive claim preserves original archive and leaves the output name unused");
  }
  auto create = PrepareArchiveJob(false, {root + "/item"});
  create.archiveFormat = "tar";
  const auto ordinary = root + "/ordinary-edits";
  std::filesystem::create_directory(ordinary);
  SetArchiveDestination(create, ordinary, "ordinary");
  if (Run(create, {}).completed != 1)
    return 2;
  archivePath = create.destination;
  const auto original = bytes(archivePath);
  const auto addition = root + "/addition";
  writeFile(addition, "editor corruption probe");
  auto edit = PrepareArchiveEditJob(archivePath, {addition}, {});
  edit.archiveOutputLeaf = outputLeaf = "edited.tar";
  injected = published = false;
  Hooks damage;
  damage.proceed = [&] {
    if (!injected)
      injected = corrupt(ordinary);
    return true;
  };
  auto rejected = Run(edit, damage);
  check(injected && !published && !rejected.completed && !rejected.errors.empty() &&
            bytes(archivePath) == original,
        "ordinary archive addition rejects same-size damaged member before replacing original");
  if (published) {
    clean(root);
    return 1;
  }
  bool stopped = false;
  Hooks cancel;
  cancel.proceed = [&] {
    if (!stopped)
      stopped = corrupt(ordinary);
    return !stopped;
  };
  rejected = Run(edit, cancel);
  check(stopped && rejected.cancelled && !published && bytes(archivePath) == original,
        "cancel while rebuilt archive is staged preserves original");
  injected = published = false;
  fault = DirectorySync;
  auto uncertain = Run(edit, {});
  fault = None;
  check(injected && published && !uncertain.completed && !uncertain.errors.empty() &&
            std::filesystem::exists(Join(ordinary, outputLeaf)) && bytes(archivePath) == original,
        "post-publication directory sync failure reports failure without damaging original");
  clean(root);
  std::cout << checks << " checks, " << failures << " failures\n";
  return failures ? 1 : 0;
}
