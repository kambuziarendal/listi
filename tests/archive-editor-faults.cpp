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
enum Fault { None, ArchiveClaim, Journal, Baseline, DirectorySync } fault = None;
std::string archivePath, journalPath, baselinePath;
bool injected = false, published = false;
enum class ReserveFault { None, Working, Saved, Candidate };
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
      const bool saved = fs::exists(entry.path() / "saved");
      if (fs::exists(entry.path() / "work" / "item") &&
          saved == (reserveFault == ReserveFault::Saved))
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
bool originalAtReportedPath(const std::string &error, const std::string &original) {
  const std::string prefix = "Inspect the previous archive at ";
  const auto start = error.find(prefix);
  if (start == std::string::npos) return false;
  const auto path = start + prefix.size();
  const auto end = error.find(" and verified output at ", path);
  return end != std::string::npos && bytes(error.substr(path, end - path)) == original;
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
extern "C" int __real_rename(const char *, const char *);
extern "C" int __wrap_rename(const char *from, const char *to) {
  if (!injected && fault == Baseline && published && to == baselinePath) {
    injected = true;
    errno = EIO;
    return -1;
  }
  return __real_rename(from, to);
}
extern "C" int __real_openat(int, const char *, int, ...);
extern "C" int __wrap_openat(int parent, const char *name, int flags, ...) {
  if (!(flags & O_CREAT))
    return __real_openat(parent, name, flags);
  va_list args;
  va_start(args, flags);
  const auto mode = va_arg(args, int);
  va_end(args);
  const bool archive = (flags & O_EXCL) && !archivePath.empty() && Leaf(archivePath) == name;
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
extern "C" int __real_renameat(int, const char *, int, const char *);
extern "C" int __wrap_renameat(int from, const char *oldPath, int to,
                                const char *newPath) {
  if (!injected && fault == Journal && published &&
      Leaf(journalPath) == newPath) {
    injected = true;
    errno = EIO;
    return -1;
  }
  return __real_renameat(from, oldPath, to, newPath);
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
  for (int scenario = 0; scenario < 4; ++scenario) {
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
    journalPath = Join(session->Directory(), "session");
    baselinePath = Join(session->Directory(), "saved");
    auto original = bytes(archivePath);
    writeFile(session->WorkingFile(), "editor corruption probe");
    if (!scenario) {
      sessionsRoot = root + "/sessions";
      activeDirectory = session->Directory();
      const auto baseline = bytes(baselinePath), journal = bytes(journalPath);
      for (auto phase : {ReserveFault::Working, ReserveFault::Saved, ReserveFault::Candidate}) {
        reserveFault = phase;
        injected = false;
        std::string error;
        try {
          if (phase == ReserveFault::Candidate)
            session->Save();
          else
            session->StartFresh();
        } catch (const std::exception &e) {
          error = e.what();
        }
        reserveFault = ReserveFault::None;
        const std::string label = phase == ReserveFault::Working ? "working copy" :
                                  phase == ReserveFault::Saved ? "baseline" : "save candidate";
        check(injected && error.find("Not enough free space") != std::string::npos,
              label + " stops at the shared reserve");
        bool clean = true;
        for (const auto &entry : std::filesystem::directory_iterator(sessionsRoot))
          clean &= entry.path() == activeDirectory;
        for (const auto &entry : std::filesystem::directory_iterator(activeDirectory))
          clean &= entry.path().filename().string().find("save-") != 0;
        check(clean && bytes(archivePath) == original && bytes(journalPath) == journal &&
                  bytes(baselinePath) == baseline &&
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
      fault = scenario == 1 ? ArchiveClaim : scenario == 2 ? Journal : Baseline;
    std::string error;
    try {
      session->Save(hooks);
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
    else if (scenario == 1)
      check(!published && !std::filesystem::exists(archivePath) && originalAtReportedPath(error, original),
            "exclusive claim failure retains original archive at the reported path");
    else {
      check(published && bytes(archivePath) != original &&
                error.find("Archive was saved") != std::string::npos,
            "recovery failure after publication reports saved archive and "
            "retained working copy");
      if (scenario == 3) {
        // Returning the working copy to the previous baseline must not be
        // mistaken for "already saved" against the newly published archive.
        writeFile(session->WorkingFile(), "original");
        bool liveRefused = false;
        try {
          session->Save();
        } catch (const std::exception &) {
          liveRefused = true;
        }
        std::string memberBytes;
        ReadFile(ChildLocation(url, "item"), [&](const char *data, size_t n) {
          memberBytes.append(data, n);
        });
        check(liveRefused && memberBytes == "editor corruption probe",
              "failed baseline publication never certifies old bytes as current");
      }
      bool refused = false;
      try {
        ArchiveEditSession::Resume(session->Directory())->Save();
      } catch (const std::exception &) {
        refused = true;
      }
      check(refused,
            "ambiguous recovery does not silently rebase source snapshot");
      if (scenario == 2) {
        published = false;
        const auto committed = bytes(archivePath);
        check(!session->Save() && !published && bytes(archivePath) == committed,
              "live retry repairs the missing journal without republishing the archive");
        check(!ArchiveEditSession::Resume(session->Directory())->Save() &&
                  !published,
              "repaired journal resumes against the committed baseline");
      }
    }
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
            originalAtReportedPath(uncertain.errors.front(), original) &&
            bytes(archivePath) != original,
        "post-publication directory sync failure reports visible archive replacement");
  clean(root);
  std::cout << checks << " checks, " << failures << " failures\n";
  return failures ? 1 : 0;
}
