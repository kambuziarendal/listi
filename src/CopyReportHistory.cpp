// SPDX-License-Identifier: MIT
#include "CopyReportHistory.h"
#include "ApplicationServices.h"
#include "FileRevisionKey.h"
#include "UnavailableVolume.h"
#include <algorithm>
#include <cerrno>
#include <filesystem>
#include <fcntl.h>
#include <unistd.h>

namespace Listi {
namespace fs = std::filesystem;
namespace {
fs::path Directory() {
  const fs::path path = SettingsPath("Listi_copy_reports").String();
  // The user's settings directory may be reached through an alias. Never
  // resolve the report directory itself: it and its snapshots must not be links.
  return fs::canonical(path.parent_path()) / path.filename();
}
constexpr size_t retained = 24;
bool ReportName(const std::string &leaf) {
  const auto split = leaf.rfind('-');
  return leaf.rfind("copy-", 0) == 0 && split > 5 && leaf.size() == split + 7 &&
         leaf.find_first_not_of("0123456789", 5) == split &&
         leaf.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789", split + 1)
             == std::string::npos;
}
void RequireFolder(const std::string &path, NodeIdentity expected) {
  struct stat folder;
  if (expected.device < 0 || lstat(path.c_str(), &folder) || !S_ISDIR(folder.st_mode) ||
      folder.st_dev != expected.device || folder.st_ino != expected.inode)
    throw std::runtime_error("Destination folder changed or is unavailable: " + path);
}
void SyncDirectory(const fs::path &folder) {
  int fd = open(folder.c_str(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
  bool ok = fd >= 0 && fsync(fd) == 0;
  if (fd >= 0) close(fd);
  if (!ok) throw std::runtime_error("Saved report directory could not be flushed.");
}
}

std::vector<std::string> SavedCopyReports() {
  auto root = Directory();
  std::vector<std::string> reports;
  if (!fs::exists(fs::symlink_status(root))) return reports;
  if (!fs::is_directory(fs::symlink_status(root)))
    throw std::runtime_error("Saved copy report location is not a directory.");
  for (const auto &entry : fs::directory_iterator(root)) {
    if (!fs::is_directory(entry.symlink_status()) ||
        !ReportName(entry.path().filename().string()))
      continue;
    auto file = entry.path() / "report.sqlite";
    if (fs::is_regular_file(fs::symlink_status(file)))
      reports.push_back(file.string());
  }
  std::sort(reports.rbegin(), reports.rend());
  return reports;
}

std::string SaveCopyReport(JobReportStore &details, const std::string &title, const std::string &summary,
                           std::string &warning) {
  const auto root = Directory();
  if (mkdir(root.c_str(), 0700) && errno != EEXIST)
    throw std::runtime_error("Cannot create saved copy report directory.");
  if (!fs::is_directory(fs::symlink_status(root)))
    throw std::runtime_error("Invalid copy report directory.");
  std::string pattern = (root / ("copy-" + std::to_string(real_time_clock_usecs()) + "-XXXXXX")).string();
  if (!mkdtemp(pattern.data()))
    throw std::runtime_error("Cannot reserve a saved copy report.");
  const fs::path directory(pattern), stage = directory / "pending", final = directory / "report.sqlite";
  try {
    int fd = open(stage.c_str(), O_CREAT | O_EXCL | O_RDWR | O_CLOEXEC, 0600);
    if (fd < 0) throw std::runtime_error("Cannot create saved report.");
    close(fd);
    details.SaveSnapshot(stage.string(), title, summary);
    fs::rename(stage, final);
    SyncDirectory(directory);
    SyncDirectory(root);
  } catch (...) {
    unlink(stage.c_str());
    rmdir(directory.c_str());
    throw;
  }
  // Concurrent window writers own unique directories. Never remove a pending report.
  try {
    const auto reports = SavedCopyReports();
    for (size_t i = retained; i < reports.size(); ++i) {
      if (unlink(reports[i].c_str()) == 0)
        rmdir(fs::path(reports[i]).parent_path().c_str());
      else if (errno != ENOENT)
        warning = "Copy report saved, but older reports could not be pruned.";
    }
  } catch (const std::exception &error) {
    warning = std::string("Copy report saved, but older reports could not be checked: ") + error.what();
  }
  return final.string();
}

struct stat CopyRetry::Check(bool requireMissing) const {
  if (witness.revision.empty() || witness.parent.device < 0 || rootIdentity.device < 0)
    throw std::runtime_error("No recorded source revision and destination identity; not retryable.");
  fs::path input(source), output(destination);
  if (!input.is_absolute() || !output.is_absolute() || !fs::path(root).is_absolute() ||
      input.lexically_normal() != input || output.lexically_normal() != output ||
      input.filename() != output.filename())
    throw std::runtime_error("Original local file and destination name cannot be verified.");
  auto &blocked = InterruptedVolumes();
  if (blocked.ContainsResolved(source) || blocked.ContainsResolved(destination) || blocked.ContainsResolved(root))
    throw std::runtime_error(kUnavailableVolumeText);
  RequireFolder(root, rootIdentity);
  const auto parent = output.parent_path();
  RequireFolder(parent.string(), witness.parent);
  const auto base = fs::canonical(root);
  const auto relative = parent.lexically_relative(base);
  if (relative.empty() || *relative.begin() == ".." || fs::canonical(parent) != parent)
    throw std::runtime_error("Destination no longer belongs to the recorded folder.");
  struct stat st;
  if (lstat(source.c_str(), &st) || !S_ISREG(st.st_mode) || FileRevisionKey(st) != witness.revision)
    throw std::runtime_error("Source changed or is no longer an available regular file.");
  if (requireMissing) {
    if (access(source.c_str(), R_OK) || access(parent.c_str(), W_OK | X_OK))
      throw std::runtime_error("Cannot read the source or write to its destination folder.");
    struct stat occupied;
    if (lstat(destination.c_str(), &occupied) == 0 || errno != ENOENT)
      throw std::runtime_error("Destination exists or cannot be checked; not replaced.");
  }
  return st;
}

Job CopyRetry::Prepare(const struct stat &st) const {
  Job job{Action::Copy, {source}, fs::path(destination).parent_path().string()};
  job.expectedDestination = witness.parent;
  job.expectedSources.emplace(source, NodeIdentity{int32_t(st.st_dev), int64_t(st.st_ino)});
  job.checkDestinationWindow = [plan = *this] { plan.Check(false); };
  return job;
}
}
