// SPDX-License-Identifier: MIT
#include "CopyReportHistory.h"
#include "ApplicationServices.h"
#include "FileRevisionKey.h"
#include "MountedVolumeScope.h"
#include "DisplayPathBytes.h"
#include "UnavailableVolume.h"
#include <algorithm>
#include <cerrno>
#include <filesystem>
#include <fcntl.h>
#include <unistd.h>
#include <sys/file.h>
#include <sqlite3.h>
#include <set>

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
  const auto first = leaf.find('-');
  if (first == std::string::npos) return false;
  const auto kind = leaf.substr(0, first);
  const auto prefix = first + 1;
  return (kind == "copy" || kind == "ftp" || kind == "extract" || kind == "create" || kind == "move") && split > prefix && leaf.size() == split + 7 &&
         leaf.find_first_not_of("0123456789", prefix) == split &&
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

struct CopyPlanJournal::Database {
  sqlite3 *db = nullptr;
  ~Database() { sqlite3_close_v2(db); }
  void Transition(const char *sql, const std::vector<std::string> &fields) {
    sqlite3_stmt *raw = nullptr;
    int rc = sqlite3_prepare_v2(db, sql, -1, &raw, nullptr);
    std::unique_ptr<sqlite3_stmt, decltype(&sqlite3_finalize)> stmt(raw, sqlite3_finalize);
    int index = 1;
    for (const auto &field : fields) {
      if (rc != SQLITE_OK) break;
      rc = sqlite3_bind_text(raw, index++, field.data(), field.size(), SQLITE_TRANSIENT);
    }
    if (rc != SQLITE_OK || sqlite3_step(raw) != SQLITE_DONE || sqlite3_changes(db) != 1)
      throw std::runtime_error("Cannot checkpoint this copy entry. Inspect the saved job.");
  }
};

CopyPlanJournal::~CopyPlanJournal() {
  database.reset();
  if (owner >= 0) close(owner);
}

std::string CopyPlanJournal::Start(const Job &job, const std::map<std::string, std::string> &revisions) {
  JobReportStore plan(job.destination, job.expectedDestination);
  std::set<std::string> names, ambiguous;
  for (const auto &source : job.sources) {
    const auto name = fs::path(source).filename().string();
    if (!names.insert(name).second) ambiguous.insert(name);
  }
  for (const auto &source : job.sources) {
    const auto name = fs::path(source).filename().string();
    EntryOutcome row{source, (fs::path(job.destination) / name).string(), "unprocessed", ""};
    plan.WriteOutcome(row, true);
    if (!ambiguous.count(name)) plan.RecordRemainder(row, revisions.at(source));
  }
  const auto root = Directory();
  if ((mkdir(root.c_str(), 0700) && errno != EEXIST) || !fs::is_directory(fs::symlink_status(root)))
    throw std::runtime_error("Cannot create the copy plan directory; nothing copied.");
  std::string pattern = (root / ("copy-" + std::to_string(real_time_clock_usecs()) + "-XXXXXX")).string();
  if (!mkdtemp(pattern.data())) throw std::runtime_error("Cannot reserve the copy plan; nothing copied.");
  const fs::path folder(pattern), stage = folder / "pending", lease = folder / "owner";
  const auto path = folder / "plan.sqlite";
  try {
    owner = open(lease.c_str(), O_CREAT | O_EXCL | O_RDWR | O_CLOEXEC, 0600);
    if (owner < 0 || flock(owner, LOCK_EX | LOCK_NB))
      throw std::runtime_error("Cannot lock the copy plan; nothing copied.");
    int fd = open(stage.c_str(), O_CREAT | O_EXCL | O_RDWR | O_CLOEXEC, 0600);
    if (fd < 0) throw std::runtime_error("Cannot create the copy plan; nothing copied.");
    close(fd);
    plan.SaveSnapshot(stage.string(), "Interrupted copy plan: " + DisplayPathBytes(Leaf(job.sources.front())),
                      "Review the original selection. Entries with an unknown outcome are not retried.", 1);
    fs::rename(stage, path);
    database = std::make_shared<Database>();
    auto &db = database->db;
    if (sqlite3_open_v2(path.c_str(), &db, SQLITE_OPEN_READWRITE | SQLITE_OPEN_NOFOLLOW, nullptr) != SQLITE_OK)
      throw std::runtime_error("Cannot open the copy plan; nothing copied.");
    // On a fixed local settings volume, commit each transition by flushing
    // appended WAL frames, rather than replacing a rollback journal each time.
    // Unsupported VFSes retain rollback mode; either mode uses FULL commits.
    struct stat settings;
    fs_info volume;
    if (!fstat(owner, &settings) && fs_stat_dev(settings.st_dev, &volume) == B_OK &&
        IsFixedLocalBfs(volume) && sqlite3_exec(db, "PRAGMA journal_mode=WAL", nullptr, nullptr, nullptr) != SQLITE_OK)
      throw std::runtime_error("Cannot initialize the copy plan journal; nothing copied.");
    if (sqlite3_exec(db, "PRAGMA synchronous=FULL; CREATE TRIGGER plan_state AFTER UPDATE ON entries "
                         "BEGIN UPDATE remainder SET status=NEW.status WHERE src=NEW.src AND dst=NEW.dst; END;",
                     nullptr, nullptr, nullptr) != SQLITE_OK)
      throw std::runtime_error("Cannot initialize the copy plan; nothing copied.");
    SyncDirectory(folder);
    SyncDirectory(root);
    directory = pattern;
  } catch (...) {
    database.reset();
    unlink(path.c_str());
    unlink(stage.c_str());
    unlink(lease.c_str());
    rmdir(folder.c_str());
    throw;
  }
  return folder.filename().string();
}
void CopyPlanJournal::CloseWriter() {
  // SQLite owns any checkpoint and sidecar cleanup. Keep the lease until
  // the final report is durable so no recovery reader can race retirement.
  database.reset();
}

void CopyPlanJournal::Begin(const std::string &source) {
  database->Transition("UPDATE entries SET status='outcome unknown' WHERE lookup=? AND status='unprocessed'", {source});
}
void CopyPlanJournal::Confirm(const EntryOutcome &row) {
  if (row.status != "copied") return;
  database->Transition("UPDATE entries SET status='copied',dst=?,digest=?,revision=? "
                       "WHERE lookup=? AND status='outcome unknown'",
                       {row.destination, row.deliveredSha256, row.deliveredRevision, row.source});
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
    else {
      const auto plan = entry.path() / "plan.sqlite";
      if (!fs::is_regular_file(fs::symlink_status(plan))) continue;
      int owner = open((entry.path() / "owner").c_str(), O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
      if (owner < 0) continue;
      if (flock(owner, LOCK_EX | LOCK_NB) == 0) reports.push_back(plan.string());
      close(owner);
    }
  }
  // Compare timestamp keys, not adapter prefixes.
  std::sort(reports.begin(), reports.end(), [](const auto &a, const auto &b) {
    const auto name = [](const auto &path) {
      auto leaf = fs::path(path).parent_path().filename().string();
      return leaf.substr(leaf.find('-') + 1);
    };
    return name(a) > name(b);
  });
  return reports;
}

std::string SaveCopyReport(JobReportStore &details, const std::string &title, const std::string &summary,
                           std::string &warning, const std::string &planDirectory) {
  const auto root = Directory();
  if (mkdir(root.c_str(), 0700) && errno != EEXIST)
    throw std::runtime_error("Cannot create saved copy report directory.");
  if (!fs::is_directory(fs::symlink_status(root)))
    throw std::runtime_error("Invalid copy report directory.");
  std::string prefix = "copy-";
  if (details.IsFtpDownload()) prefix = "ftp-";
  if (details.IsExtraction()) prefix = "extract-";
  if (details.IsArchiveCreation()) prefix = "create-";
  if (details.IsLocalMove()) prefix = "move-";
  std::string pattern = (root / (prefix + std::to_string(real_time_clock_usecs()) + "-XXXXXX")).string();
  if (!planDirectory.empty()) pattern = planDirectory;
  else if (!mkdtemp(pattern.data()))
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
  if (!planDirectory.empty()) {
    unlink((directory / "plan.sqlite").c_str());
    unlink((directory / "owner").c_str());
  }
  // Concurrent window writers own unique directories. Never remove a pending report.
  try {
    const auto reports = SavedCopyReports();
    size_t count = 0;
    for (const auto &path : reports) {
      const auto directory = fs::path(path).parent_path();
      if (fs::path(path).filename() != "report.sqlite" || directory.filename().string().rfind(prefix, 0) != 0 || ++count <= retained) continue;
      if (unlink(path.c_str()) == 0)
        rmdir(directory.c_str());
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

CopyRemainderPreview ReviewCopyRemainder(const JobReportStore &report) {
  CopyRemainderPreview preview;
  if (!report.HasCopyRemainder())
    throw std::runtime_error("No recorded resume selection.");
  size_t copied = 0, excluded = 0;
  for (size_t offset = 0;; offset += JobReportStore::kPageSize) {
    const auto page = report.Page(offset, JobReportStore::kPageSize);
    if (page.incomplete) throw std::runtime_error("Incomplete report; nothing queued.");
    for (const auto &row : page.outcomes) {
      const auto witness = report.RemainderFor(row);
      if (witness.revision.empty()) {
        preview.description += "\n" + DisplayPathBytes(row.source) + ": " + OutcomeLabel(row.status) +
            "; no verified resume record. Not queued.";
        ++excluded;
        continue;
      }
      CopyRetry plan{row.source, row.destination, report.copyDestination, witness, report.copyFolder};
      preview.description += "\n" + DisplayPathBytes(row.source) + " to " + DisplayPathBytes(row.destination);
      try {
        if (row.status == "copied") {
          plan.Check(false);
          struct stat delivered;
          if (row.deliveredRevision.empty() || lstat(row.destination.c_str(), &delivered) ||
              !S_ISREG(delivered.st_mode) || FileRevisionKey(delivered) != row.deliveredRevision)
            throw std::runtime_error("Previous delivery cannot be verified. Inspect it before copying again.");
          preview.description += ": already copied; recorded revisions match.";
          ++copied;
          continue;
        }
        plan.Check(true);
        preview.eligible.push_back(std::move(plan));
        preview.description += ": ready.";
      } catch (const std::exception &error) {
        preview.description += ": not eligible. " + DisplayPathBytes(error.what());
        ++excluded;
      }
    }
    if (page.total - offset <= JobReportStore::kPageSize) break;
  }
  preview.description = "Resume preview: " + std::to_string(preview.eligible.size()) + " ready, " +
      std::to_string(copied) + " previous deliveries unchanged by revision (not queued), " + std::to_string(excluded) +
      " other entries excluded. Nothing queued." + preview.description;
  return preview;
}

Job PrepareCopyRemainder(const std::vector<CopyRetry> &plans) {
  if (plans.empty()) throw std::runtime_error("No eligible files.");
  const auto &first = plans.front();
  Job job{Action::Copy, {}, first.root};
  job.expectedDestination = first.rootIdentity;
  for (const auto &plan : plans) {
    const auto st = plan.Check(true);
    if (plan.root != first.root || fs::path(plan.destination).parent_path() != first.root ||
        plan.rootIdentity.device != first.rootIdentity.device || plan.rootIdentity.inode != first.rootIdentity.inode ||
        !job.resumeSources.emplace(plan.source, st).second)
      throw std::runtime_error("Resume selection does not share one verified destination.");
    job.sources.push_back(plan.source);
    job.expectedSources.emplace(plan.source, NodeIdentity{int32_t(st.st_dev), int64_t(st.st_ino)});
  }
  job.checkDestinationWindow = [root = first.root, folder = first.rootIdentity] { RequireFolder(root, folder); };
  return job;
}

Job CopyRetry::Prepare(const struct stat &st) const {
  Job job{Action::Copy, {source}, fs::path(destination).parent_path().string()};
  job.expectedDestination = witness.parent;
  job.expectedSources.emplace(source, NodeIdentity{int32_t(st.st_dev), int64_t(st.st_ino)});
  job.checkDestinationWindow = [plan = *this] { plan.Check(false); };
  return job;
}
}
