// SPDX-License-Identifier: MIT
#include "JobReportStore.h"
#include "FileOperation.h"
#include "ExtractionHistory.h"
#include "ArchiveCreationHistory.h"
#include "FileRevisionKey.h"
#include "VirtualFile.h"
#include <stdexcept>

#include <sqlite3.h>
#include <algorithm>
#include <map>
#include <mutex>

namespace Listi {
namespace {
struct Statement {
  sqlite3_stmt *stmt = nullptr;
  ~Statement() { sqlite3_finalize(stmt); }

  bool Prepare(sqlite3 *db, const char *sql) {
    return sqlite3_prepare_v2(db, sql, -1, &stmt, nullptr) == SQLITE_OK;
  }
};
const char *String(sqlite3_stmt *stmt, int column) {
  const auto *value = sqlite3_column_text(stmt, column);
  return value ? reinterpret_cast<const char *>(value) : "";
}
bool Bind(sqlite3_stmt *stmt, int column, const std::string &value) {
  return sqlite3_bind_text64(stmt, column, value.data(), value.size(),
                             SQLITE_TRANSIENT, SQLITE_UTF8) == SQLITE_OK;
}
EntryOutcome ReadOutcome(sqlite3_stmt *row) {
  return {String(row, 0), String(row, 1), String(row, 2), String(row, 3), {}, String(row, 4), String(row, 5)};
}
std::string Detail(const EntryOutcome &entry) {
  std::string detail = entry.detail;
  if (entry.upload) {
    const auto &upload = *entry.upload;
    if (upload.bytesWritten)
      detail += "\n  Bytes acknowledged by transport: " + std::to_string(*upload.bytesWritten);
    if (upload.destinationSizeChecked)
      detail += "\n  Staged file size checked.";
    if (upload.contentVerified)
      detail += "\n  Staged contents verified.";
    if (upload.publication == Publication::NotAttempted)
      detail += "\n  Final name not published.";
    else if (upload.publication == Publication::Unknown)
      detail += "\n  Destination publication not confirmed.";
    else if (upload.publication == Publication::Published)
      detail += "\n  Destination published.";
    if (upload.sourceRetained)
      detail += "\n  Source retained.";
    for (const auto &path : upload.recoveryPaths)
      detail += "\n  Recovery path: " + path;
  }
  return detail;
}
// A decoded local filename may itself contain a URL query, userinfo or
// another encoded URL. Withhold such names on both sides, not just the source.
bool SafeReportName(const std::string &name) {
  return !name.empty() && name.find_first_of("?#@%=;:\\") == std::string::npos &&
         std::none_of(name.begin(), name.end(), [](unsigned char c) { return c < 32 || c == 127; });
}
struct FtpSelection {
  std::string label, target;
  std::string status = "unprocessed";
};
constexpr size_t kEmergencyRows = 16;
} // namespace

std::string OutcomeLabel(const std::string &status) {
  if (status == "source-retained")
    return "Copied; source retained";
  if (status == "published-flush-failed")
    return "Published; directory flush failed";
  if (status == "published-recovery-pending")
    return "Published; recovery pending";
  if (status == "partial")
    return "Partially completed";
  if (status == "unprocessed")
    return "Not processed";
  if (status.empty())
    return "Unknown";
  std::string label(status);
  if (label.front() >= 'a' && label.front() <= 'z')
    label.front() -= 'a' - 'A';
  return label;
}

struct JobReportStore::State {
  sqlite3 *db = nullptr;
  Statement write, find, error;
  mutable std::mutex lock;
  size_t outcomes = 0, errors = 0, storedErrors = 0;
  bool incomplete = false;
  enum class Kind { LocalCopy = 0, FtpDownload = 1, Extraction = 2, Creation = 3, Move = 4 }; // Saved report_kind values.
  Kind kind = Kind::LocalCopy;
  bool localCopy = false, allEntriesCopied = false;
  size_t moveRoots = 0;
  std::string moveTitle, moveDestination, copyOutcomeSummary;
  std::unique_ptr<ExtractionHistory> extraction;
  std::unique_ptr<ArchiveCreationHistory> creation;
  std::vector<std::string> liveArchiveErrors;
  // Raw URL keys are worker-only, never bound to SQL. Discard on handoff.
  std::map<std::string, FtpSelection> ftpEntries;
  // Keep a small high-priority sample if the temp filesystem fails. The real
  // transfer and its separate recovery journals must remain independent.
  std::map<std::string, EntryOutcome> important;
  std::vector<std::string> recentErrors;

  ~State() { sqlite3_close_v2(db); }
};

JobReportStore::JobReportStore(std::string destination, NodeIdentity folder, std::unique_ptr<State> storage)
    : copyDestination(std::move(destination)), copyFolder(folder), state(std::move(storage)) {}

JobReportStore::JobReportStore(std::string destination, NodeIdentity folder)
    : JobReportStore(std::move(destination), folder, std::make_unique<State>()) {
  auto &s = *state;
  // Empty filename is SQLite's private temporary database, removed on close.
  // Set the temp store and cache explicitly; the history's page cache is small.
  s.incomplete =
      sqlite3_open_v2("", &s.db, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE,
                      nullptr) != SQLITE_OK ||
      sqlite3_exec(s.db,
          "PRAGMA temp_store=FILE; PRAGMA cache_size=-128;"
          "PRAGMA journal_mode=MEMORY; PRAGMA synchronous=OFF;"
          "CREATE TABLE entries(id INTEGER PRIMARY KEY, lookup TEXT UNIQUE, src TEXT NOT NULL,"
          " dst TEXT NOT NULL, status TEXT NOT NULL, detail TEXT NOT NULL, digest TEXT NOT NULL, revision TEXT NOT NULL);"
          "CREATE TABLE remainder(src TEXT PRIMARY KEY, dst TEXT NOT NULL, status TEXT NOT NULL, revision TEXT NOT NULL);"
          "CREATE TABLE retry(src TEXT PRIMARY KEY, dst TEXT NOT NULL, revision TEXT NOT NULL, dev INTEGER, node INTEGER);"
          "CREATE TABLE errors(id INTEGER PRIMARY KEY, message TEXT NOT NULL);",
          nullptr, nullptr, nullptr) != SQLITE_OK ||
      !s.write.Prepare(s.db,
          "INSERT INTO entries(lookup,src,dst,status,detail,digest,revision) VALUES(?,?,?,?,?,?,?) "
          "ON CONFLICT(lookup) DO UPDATE SET dst=excluded.dst,"
          "status=excluded.status,detail=excluded.detail,digest=excluded.digest,revision=excluded.revision") ||
      !s.find.Prepare(s.db, "SELECT src,dst,status,detail,digest,revision FROM entries WHERE lookup=?") ||
      !s.error.Prepare(s.db, "INSERT INTO errors(message) VALUES(?)");
}
bool JobReportStore::IsFtpToLocalCopy(const Job &job) {
  if (job.action != Action::Copy || job.sources.empty() ||
      job.destination.empty() || job.destination.front() != '/')
    return false;
  return std::all_of(job.sources.begin(), job.sources.end(), IsFtpLocation);
}

std::shared_ptr<JobReportStore> JobReportStore::ForJob(const Job &job, bool captureReceipt) {
  const bool ftp = IsFtpToLocalCopy(job);
  auto report = std::make_shared<JobReportStore>(
      captureReceipt && job.action == Action::Copy && (!ftp || SafeReportName(job.destination)) ? job.destination : "",
      job.expectedDestination);
  const auto absolute = [](const auto &path) { return !path.empty() && path.front() == '/'; };
  report->state->localCopy = job.action == Action::Copy && absolute(job.destination) &&
      !job.sources.empty() && std::all_of(job.sources.begin(), job.sources.end(), absolute);
  if (job.action == Action::Move && absolute(job.destination) && !job.sources.empty() &&
      std::all_of(job.sources.begin(), job.sources.end(), absolute)) {
    auto &s = *report->state;
    s.kind = State::Kind::Move;
    s.moveTitle = "Move: " + LocationLeaf(job.sources.front());
    s.moveDestination = job.destination;
    // Reserve the first rows for the requested roots, including entries never
    // reached. The worker updates them by source, appending observed children.
    for (const auto &source : job.sources) {
      const auto leaf = LocationLeaf(source);
      const auto target = leaf.empty() ? "" : job.destination + (job.destination.back() == '/' ? "" : "/") + leaf;
      report->StoreOutcome({source, target, "unprocessed", ""}, true);
    }
    s.moveRoots = report->OutcomeCount();
    return report;
  }
  if (job.action == Action::CreateArchive) {
    report->state->kind = State::Kind::Creation;
    report->state->creation = std::make_unique<ArchiveCreationHistory>(job);
    return report;
  }
  if (job.action == Action::ExtractArchive) {
    report->state->kind = State::Kind::Extraction;
    report->state->extraction = std::make_unique<ExtractionHistory>(job);
    for (const auto &source : job.sources)
      report->ExtractionMember(source, LocationLeaf(source), "not confirmed");
  }
  if (!ftp) return report;
  report->state->kind = State::Kind::FtpDownload;
  for (size_t i = 0; i < job.sources.size(); ++i) {
    const auto &source = job.sources[i];
    std::string leaf;
    try {
      // Literal URL query/fragment tails can themselves contain slashes.
      // Encoded characters in an FTP parent, however, are not part of the leaf.
      if (source.find_first_of("?#") == std::string::npos) leaf = LocationLeaf(source);
    } catch (const std::runtime_error &) {} // Invalid URL: ordinal only.
    const bool safe = SafeReportName(leaf);
    FtpSelection item;
    item.label = "#" + std::to_string(i + 1) + " " + (safe ? leaf : "[name withheld]");
    if (safe && SafeReportName(job.destination))
      item.target = ChildLocation(job.destination, leaf);
    report->StoreOutcome({item.label, item.target, item.status, "No delivery was recorded."}, true);
    report->state->ftpEntries.emplace(source, std::move(item));
  }
  return report;
}

bool JobReportStore::IsFtpDownload() const { return state->kind == State::Kind::FtpDownload; }
bool JobReportStore::IsExtraction() const { return state->kind == State::Kind::Extraction; }
bool JobReportStore::IsArchiveCreation() const { return state->kind == State::Kind::Creation; }
bool JobReportStore::IsLocalMove() const { return state->kind == State::Kind::Move; }
std::string JobReportStore::MoveTitle() const { return state->moveTitle; }
std::string JobReportStore::MoveSummary(const std::string &jobSummary) const {
  return jobSummary + "\nHistorical local move. Destination folder: " + state->moveDestination +
         "\nSelected entries: " + std::to_string(state->moveRoots) +
         ". Source and destination have not been checked again.";
}
bool JobReportStore::CanSaveReceipt() const {
  return (state->kind == State::Kind::LocalCopy || IsFtpDownload()) && !copyDestination.empty();
}
void JobReportStore::CreationReached(CreationPhase phase) {
  if (state->creation) state->creation->phase = phase;
}
std::string JobReportStore::CreationSummary(bool cancelled, bool beforeStart) const {
  return state->creation->Summary(cancelled, beforeStart, ErrorCount() != 0);
}
std::string JobReportStore::CreationTitle() const {
  const auto &target = state->creation->destination;
  return target.empty() ? "Create archive" : "Create archive: " + LocationLeaf(target);
}
bool JobReportStore::CanPreviewRetry() const {
  return state->kind == State::Kind::LocalCopy && !copyDestination.empty() && ErrorCount() > 0;
}

void JobReportStore::ExtractionMember(const std::string &source, const std::string &relativeTarget,
                                      const char *status) {
  if (!state->extraction || relativeTarget.empty()) return;
  const auto member = ParseLocation(source);
  if (!member.Archive() || member.path.size() <= 1) return;
  StoreOutcome({member.path.substr(1), state->extraction->destination + "/" + relativeTarget,
                status, ""}, true);
}

void JobReportStore::ExtractionPublished(ExtractionPublication phase) {
  if (state->extraction) state->extraction->publication = phase;
}

std::string JobReportStore::ExtractionTitle() const {
  return "Extract archive: " + LocationLeaf(state->extraction->destination);
}

std::string JobReportStore::FinishExtraction(bool cancelled, bool beforeStart) {
  const auto phase = state->extraction->publication;
  const char *staged = phase == ExtractionPublication::Confirmed ? "extracted" :
      phase == ExtractionPublication::NotPublished ? "staged; not published" : "staged; publication not confirmed";
  Statement resolve;
  if (!state->incomplete &&
      (!resolve.Prepare(state->db, "UPDATE entries SET status=? WHERE status='staged'")
       || !Bind(resolve.stmt, 1, staged) || sqlite3_step(resolve.stmt) != SQLITE_DONE))
    state->incomplete = true;
  if (beforeStart && !state->incomplete &&
      sqlite3_exec(state->db, "UPDATE entries SET status='unprocessed' WHERE status='not confirmed'",
                   nullptr, nullptr, nullptr) != SQLITE_OK)
    state->incomplete = true;
  return state->extraction->Summary(cancelled, beforeStart, ErrorCount() != 0);
}

void JobReportStore::FinishFtpEntry(const std::string &source, const std::string &status) {
  auto item = state->ftpEntries.find(source);
  if (item != state->ftpEntries.end() && item->second.status == "unprocessed")
    WriteOutcome({source, "", status, ""}, true);
}

std::string JobReportStore::FtpSummary(bool cancelled) const {
  std::map<std::string, size_t> counts;
  for (const auto &entry : state->ftpEntries) {
    const auto &status = entry.second.status;
    ++counts[status.rfind("published-", 0) == 0 ? "not confirmed" : status];
  }
  std::string summary = cancelled ? "FTP download cancelled. " : "FTP download. ";
  summary += std::to_string(counts["copied"]) + " copied, " +
             std::to_string(counts["skipped"]) + " skipped, " +
             std::to_string(counts["failed"]) + " failed, " +
             std::to_string(counts["cancelled"]) + " cancelled, " +
             std::to_string(counts["unprocessed"]) + " not processed, " +
             std::to_string(counts["not confirmed"]) + " not confirmed.";
  return summary + "\nHistorical outcome only. Files have not been checked again.";
}

JobReportStore::~JobReportStore() = default;

EntryOutcome JobReportStore::FindOutcome(const std::string &source) {
  auto &s = *state;
  if (!s.incomplete && Bind(s.find.stmt, 1, source)) {
    const int status = sqlite3_step(s.find.stmt);
    auto row = status == SQLITE_ROW ? ReadOutcome(s.find.stmt)
                                    : EntryOutcome{source, "", "unprocessed", ""};
    sqlite3_reset(s.find.stmt);
    if (status == SQLITE_DONE || status == SQLITE_ROW)
      return row;
    s.incomplete = true;
  }
  s.incomplete = true;
  auto found = s.important.find(source);
  return found == s.important.end() ? EntryOutcome{source, "", "unprocessed", ""}
                                    : found->second;
}

void JobReportStore::WriteOutcome(const EntryOutcome &row, bool update, const std::string &selectedRoot) {
  // ExtractionMember maps actual inner stages to public names. Archive creation
  // reports only the publisher's single output, never its inputs as members.
  if (IsExtraction() || IsArchiveCreation()) return;
  if (!IsFtpDownload()) {
    StoreOutcome(row, update);
    return;
  }
  const auto found = state->ftpEntries.find(row.source);
  if (found == state->ftpEntries.end()) {
    // Keep actual regular-file deliveries from a selected folder available
    // for the existing local receipt verifier. Never retain the remote path.
    const auto root = state->ftpEntries.find(selectedRoot);
    if (root != state->ftpEntries.end() && !root->second.target.empty() &&
        row.status == "copied" && !row.deliveredSha256.empty() &&
        row.destination.rfind(root->second.target + "/", 0) == 0 && SafeReportName(row.destination)) {
      StoreOutcome({"In " + root->second.label, row.destination, "copied", "",
                    {}, row.deliveredSha256, row.deliveredRevision}, false);
    }
    return;
  }
  auto &item = found->second;
  EntryOutcome safe{item.label, item.target, row.status, ""};
  if (row.status == "copied" && !row.destination.empty() &&
      (item.target.empty() || row.destination == item.target)) {
    if (!row.detail.empty()) safe.detail = "Copied with reported limitations.";
    if (!item.target.empty()) {
      safe.deliveredSha256 = row.deliveredSha256;
      safe.deliveredRevision = row.deliveredRevision;
    }
  } else if (row.status == "failed")
    safe.detail = "Download failed before confirmed delivery.";
  else if (row.status == "cancelled")
    safe.detail = "Download interrupted before confirmed delivery.";
  else if (row.status == "published-flush-failed")
    safe.detail = "Published, but directory flush failed. Durable delivery was not confirmed.";
  else if (row.status == "published-recovery-pending")
    safe.detail = "Published, but recovery remains pending. Inspect the local destination.";
  else if (row.status == "unprocessed")
    safe.detail = "No delivery was recorded.";
  else if (row.status != "skipped") {
    safe.status = "not confirmed";
    if (row.status == "partial")
      safe.detail = "Partially completed; final delivery was not confirmed.";
    else if (row.status == "folder contents unconfirmed")
      safe.detail = "Folder completeness was not verified. See any recorded file deliveries.";
    else
      safe.detail = "Final delivery could not be confirmed. Inspect the local destination.";
  }
  if (safe.destination.empty()) safe.detail += " Local target name withheld.";
  item.status = safe.status;
  StoreOutcome(safe, true);
}

void JobReportStore::StoreOutcome(const EntryOutcome &row, bool update) {
  auto &s = *state;
  const std::string detail = Detail(row);
  if (!s.incomplete) {
    auto stmt = s.write.stmt;
    sqlite3_set_last_insert_rowid(s.db, 0);
    const bool key = update ? Bind(stmt, 1, row.source)
                            : sqlite3_bind_null(stmt, 1) == SQLITE_OK;
    const bool ok = key && Bind(stmt, 2, row.source) &&
                    Bind(stmt, 3, row.destination) && Bind(stmt, 4, row.status) &&
                    Bind(stmt, 5, detail) && Bind(stmt, 6, row.deliveredSha256) &&
                    Bind(stmt, 7, row.deliveredRevision) && sqlite3_step(stmt) == SQLITE_DONE;
    sqlite3_reset(stmt);
    if (ok) {
      if (sqlite3_last_insert_rowid(s.db) != 0)
        ++s.outcomes;
      return;
    }
    s.incomplete = true;
  }
  if (!detail.empty() || row.status == "partial" || row.status == "failed" ||
      row.status == "outcome unknown" || row.status.rfind("published-", 0) == 0) {
    if (s.important.size() == kEmergencyRows && !s.important.count(row.source))
      s.important.erase(s.important.begin());
    s.important[row.source] = {row.source, row.destination, row.status, detail};
  }
}

void JobReportStore::AddError(const std::string &rawMessage) {
  std::string message = rawMessage;
  if (IsFtpDownload()) message = "FTP download error. See the selected entries below.";
  if (IsExtraction() || IsArchiveCreation()) {
    // Keep live recovery diagnostics available, but never persist a tool's
    // stderr, credentials or a private staging path in the historical report.
    if (state->liveArchiveErrors.size() < kEmergencyRows)
      state->liveArchiveErrors.push_back(rawMessage);
    if (rawMessage == "The destination already exists or is unavailable. Choose another name; nothing was replaced." ||
        rawMessage == "Could not publish the extracted folder. Check the destination." ||
        rawMessage == "Archive changed during extraction." ||
        rawMessage == "Archive parts changed after selection. Reload and select again." ||
        rawMessage == "The destination folder was replaced. Choose it again." ||
        rawMessage == "A selected source was replaced. Select it again.")
      message = rawMessage;
    else if (IsArchiveCreation())
      message = "Archive creation reported an error. See the recorded publication outcome.";
    else
      message = "Extraction reported an error. See the recorded publication and member outcomes.";
  }
  auto &s = *state;
  ++s.errors;
  if (!s.incomplete && Bind(s.error.stmt, 1, message)) {
    const bool written = sqlite3_step(s.error.stmt) == SQLITE_DONE;
    sqlite3_reset(s.error.stmt);
    if (written) {
      ++s.storedErrors;
      return;
    }
  }
  s.incomplete = true;
  if (s.recentErrors.size() == kEmergencyRows)
    s.recentErrors.erase(s.recentErrors.begin());
  s.recentErrors.push_back(message);
}

void JobReportStore::RecordRetry(const std::string &source, const std::string &destination,
                                 const struct stat &revision, NodeIdentity parent) {
  auto &s = *state;
  Statement insert;
  if (state->kind != State::Kind::LocalCopy || s.incomplete || parent.device < 0 || !S_ISREG(revision.st_mode))
    return;
  // A repeated/ambiguous claim to the same source is not a retry authority.
  if (!insert.Prepare(s.db, "INSERT INTO retry VALUES(?,?,?,?,?) ON CONFLICT(src) DO UPDATE SET revision=''")
      || !Bind(insert.stmt, 1, source) || !Bind(insert.stmt, 2, destination)
      || !Bind(insert.stmt, 3, FileRevisionKey(revision))
      || sqlite3_bind_int64(insert.stmt, 4, parent.device) != SQLITE_OK
      || sqlite3_bind_int64(insert.stmt, 5, parent.inode) != SQLITE_OK
      || sqlite3_step(insert.stmt) != SQLITE_DONE)
    s.incomplete = true;
}

JobReportStore::RetryWitness JobReportStore::RetryFor(const EntryOutcome &row) const {
  auto &s = *state;
  std::lock_guard<std::mutex> guard(s.lock);
  Statement query;
  if (state->kind != State::Kind::LocalCopy || row.status != "failed" || s.incomplete ||
      !query.Prepare(s.db, "SELECT revision,dev,node FROM retry WHERE src=? AND dst=?") ||
      !Bind(query.stmt, 1, row.source) || !Bind(query.stmt, 2, row.destination) ||
      sqlite3_step(query.stmt) != SQLITE_ROW)
    return {};
  return {String(query.stmt, 0), {sqlite3_column_int(query.stmt, 1), sqlite3_column_int64(query.stmt, 2)}};
}

void JobReportStore::RecordRemainder(const EntryOutcome &row, const std::string &revision) {
  if (copyFolder.device < 0 || copyDestination.empty() || revision.empty() ||
      state->kind != State::Kind::LocalCopy || Incomplete() ||
      (row.status != "unprocessed" && row.status != "failed" && row.status != "copied")) return;
  if (row.status == "failed" && RetryFor(row).revision != revision) return;
  Statement insert;
  if (!insert.Prepare(state->db, "INSERT INTO remainder VALUES(?,?,?,?)") ||
      !Bind(insert.stmt, 1, row.source) || !Bind(insert.stmt, 2, row.destination) ||
      !Bind(insert.stmt, 3, row.status) || !Bind(insert.stmt, 4, revision) ||
      sqlite3_step(insert.stmt) != SQLITE_DONE)
    state->incomplete = true;
}

bool JobReportStore::HasCopyRemainder() const {
  std::lock_guard<std::mutex> guard(state->lock);
  Statement query;
  return state->kind == State::Kind::LocalCopy && !Incomplete() &&
      query.Prepare(state->db, "SELECT 1 FROM remainder WHERE status IN ('unprocessed','failed') LIMIT 1") && sqlite3_step(query.stmt) == SQLITE_ROW;
}

JobReportStore::RetryWitness JobReportStore::RemainderFor(const EntryOutcome &row) const {
  std::lock_guard<std::mutex> guard(state->lock);
  Statement query;
  if (state->kind != State::Kind::LocalCopy || Incomplete() ||
      (row.status != "failed" && row.status != "unprocessed" && row.status != "copied") ||
      !query.Prepare(state->db, "SELECT revision FROM remainder WHERE src=? AND dst=? AND status=?") ||
      !Bind(query.stmt, 1, row.source) || !Bind(query.stmt, 2, row.destination) ||
      !Bind(query.stmt, 3, row.status) || sqlite3_step(query.stmt) != SQLITE_ROW)
    return {};
  return {String(query.stmt, 0), copyFolder};
}

namespace {
struct ConnectionHandle {
  sqlite3 *db = nullptr;
  ~ConnectionHandle() { sqlite3_close_v2(db); }
};
}
void JobReportStore::SaveSnapshot(const std::string &path, const std::string &title,
                                  const std::string &summary, int planVersion) {
  ConnectionHandle output;
  if (Incomplete() || sqlite3_open_v2(path.c_str(), &output.db,
      SQLITE_OPEN_READWRITE | SQLITE_OPEN_NOFOLLOW, nullptr) != SQLITE_OK)
    throw std::runtime_error("Cannot open saved copy report.");
  auto *backup = sqlite3_backup_init(output.db, "main", state->db, "main");
  if (!backup)
    throw std::runtime_error("Cannot start saving copy details.");
  const auto copied = sqlite3_backup_step(backup, -1);
  const auto finished = sqlite3_backup_finish(backup);
  if (copied != SQLITE_DONE || finished != SQLITE_OK ||
      sqlite3_exec(output.db, "PRAGMA synchronous=FULL; CREATE TABLE report(title,summary,folder,dev,node,ftp_download,report_kind,move_roots);",
                   nullptr, nullptr, nullptr) != SQLITE_OK)
    throw std::runtime_error("Could not save complete copy details.");
  if (planVersion && sqlite3_exec(output.db, ("PRAGMA user_version=" + std::to_string(planVersion)).c_str(),
                                 nullptr, nullptr, nullptr) != SQLITE_OK)
    throw std::runtime_error("Could not record the copy plan version.");
  Statement header;
  if (!header.Prepare(output.db, "INSERT INTO report VALUES(?,?,?,?,?,?,?,?)")
      || !Bind(header.stmt, 1, title) || !Bind(header.stmt, 2, summary)
      || !Bind(header.stmt, 3, copyDestination)
      || sqlite3_bind_int(header.stmt, 4, copyFolder.device) != SQLITE_OK
      || sqlite3_bind_int64(header.stmt, 5, copyFolder.inode) != SQLITE_OK
      || sqlite3_bind_int(header.stmt, 6, IsFtpDownload()) != SQLITE_OK
      || sqlite3_bind_int(header.stmt, 7, static_cast<int>(state->kind)) != SQLITE_OK
      || sqlite3_bind_int64(header.stmt, 8, state->moveRoots) != SQLITE_OK
      || sqlite3_step(header.stmt) != SQLITE_DONE)
    throw std::runtime_error("Could not finish saved copy report.");
}

std::shared_ptr<JobReportStore> JobReportStore::OpenSnapshot(const std::string &path,
                                               std::string &title, std::string &summary, int planVersion) {
  ConnectionHandle input;
  Statement header;
  if (sqlite3_open_v2(path.c_str(), &input.db, (planVersion ? SQLITE_OPEN_READWRITE : SQLITE_OPEN_READONLY) | SQLITE_OPEN_NOFOLLOW,
                      nullptr) != SQLITE_OK ||
      !header.Prepare(input.db, "SELECT title,summary,folder,dev,node,(SELECT count(*) FROM entries),"
                                "(SELECT count(*) FROM errors) FROM report") ||
      sqlite3_step(header.stmt) != SQLITE_ROW)
    throw std::runtime_error("Saved copy report could not be read: " + path);
  Statement version;
  if (planVersion && (!version.Prepare(input.db, "PRAGMA user_version") ||
                      sqlite3_step(version.stmt) != SQLITE_ROW ||
                      sqlite3_column_int(version.stmt, 0) != planVersion))
    throw std::runtime_error("Unsupported saved copy plan version.");
  title = String(header.stmt, 0);
  summary = String(header.stmt, 1);
  NodeIdentity folder{sqlite3_column_int(header.stmt, 3), sqlite3_column_int64(header.stmt, 4)};
  auto s = std::make_unique<State>();
  Statement kind;
  if (kind.Prepare(input.db, "SELECT report_kind FROM report") && sqlite3_step(kind.stmt) == SQLITE_ROW) {
    s->kind = static_cast<State::Kind>(sqlite3_column_int(kind.stmt, 0));
  } else {
    // R52 FTP reports used a flag; older local reports have neither column.
    Statement legacy;
    if (legacy.Prepare(input.db, "SELECT ftp_download FROM report") &&
        sqlite3_step(legacy.stmt) == SQLITE_ROW && sqlite3_column_int(legacy.stmt, 0))
      s->kind = State::Kind::FtpDownload;
  }
  if (s->kind == State::Kind::Move) {
    Statement count;
    if (!count.Prepare(input.db, "SELECT move_roots FROM report") || sqlite3_step(count.stmt) != SQLITE_ROW)
      throw std::runtime_error("Cannot read the saved move selection.");
    s->moveRoots = sqlite3_column_int64(count.stmt, 0);
  }
  s->db = input.db;
  input.db = nullptr;
  s->outcomes = sqlite3_column_int64(header.stmt, 5);
  s->errors = s->storedErrors = sqlite3_column_int64(header.stmt, 6);
  auto report = std::shared_ptr<JobReportStore>(new JobReportStore(String(header.stmt, 2), folder, std::move(s)));
  report->Seal();
  return report;
}

void JobReportStore::Seal() {
  if (state->kind == State::Kind::LocalCopy && (state->localCopy || !copyDestination.empty())) {
    // Count final rows, not progress events, requested roots or receipt hashes.
    // Other (including future or empty) statuses never imply delivery.
    Statement totals;
    auto &text = state->copyOutcomeSummary;
    text = "Copy outcomes not confirmed: entry records unavailable or incomplete.";
    if (!Incomplete() && totals.Prepare(state->db,
        "SELECT count(*),count(CASE WHEN status='copied' THEN 1 END),"
        "count(CASE WHEN status='skipped' THEN 1 END),"
        "count(CASE WHEN status IN ('failed','incompatible') THEN 1 END) FROM entries") &&
        sqlite3_step(totals.stmt) == SQLITE_ROW) {
      const auto total = sqlite3_column_int64(totals.stmt, 0);
      const auto copied = sqlite3_column_int64(totals.stmt, 1);
      const auto skipped = sqlite3_column_int64(totals.stmt, 2);
      const auto failed = sqlite3_column_int64(totals.stmt, 3);
      state->allEntriesCopied = total > 0 && copied == total;
      if (total != 0)
        text = "Recorded entries: " + std::to_string(copied) + " confirmed copied, " +
               std::to_string(skipped) + " skipped, " + std::to_string(failed) + " failed, " +
               std::to_string(total - copied - skipped - failed) + " unconfirmed.";
    }
  }
  state->ftpEntries.clear();
  // No more source updates after handoff. Return SQLite's cache memory.
  if (state->db)
    sqlite3_db_release_memory(state->db);
}
bool JobReportStore::HasUnconfirmedLocalCopy() const {
  return state->localCopy && !state->allEntriesCopied;
}
const std::string &JobReportStore::CopyOutcomeSummary() const { return state->copyOutcomeSummary; }
bool JobReportStore::Incomplete() const { return state->incomplete; }
size_t JobReportStore::OutcomeCount() const { return state->outcomes; }
size_t JobReportStore::ErrorCount() const { return state->errors; }

ReportPage JobReportStore::Page(size_t start, size_t limit) const {
  const auto &s = *state;
  std::lock_guard<std::mutex> guard(s.lock);
  ReportPage page;
  const size_t errors = s.storedErrors + s.recentErrors.size();
  page.total = errors + s.outcomes + s.important.size();
  page.incomplete = s.incomplete;
  if (start >= page.total)
    return page;
  const auto end = start + std::min({page.total - start, limit, kPageSize});
  auto read = [&](const char *sql, size_t first, size_t last, auto consume) {
    if (first >= last)
      return;
    Statement query;
    if (!query.Prepare(s.db, sql) ||
        sqlite3_bind_int64(query.stmt, 1, first + 1) != SQLITE_OK ||
        sqlite3_bind_int64(query.stmt, 2, last) != SQLITE_OK) {
      page.incomplete = true;
      return;
    }
    size_t count = 0;
    while (sqlite3_step(query.stmt) == SQLITE_ROW) {
      consume(query.stmt);
      ++count;
    }
    page.incomplete |= count != last - first;
  };
  // Put errors and any emergency details first so failures are easy to find.
  read("SELECT message FROM errors WHERE id BETWEEN ? AND ? ORDER BY id",
       start, std::min(end, s.storedErrors), [&](sqlite3_stmt *row) {
         const auto index = start + page.errors.size();
         page.errors.emplace_back(index < s.liveArchiveErrors.size()
             ? s.liveArchiveErrors[index] : String(row, 0));
       });
  for (size_t i = std::max(start, s.storedErrors); i < std::min(end, errors); ++i)
    page.errors.push_back(s.recentErrors[i - s.storedErrors]);
  const size_t storedStart = errors + s.important.size();
  size_t i = errors;
  for (const auto &entry : s.important) {
    if (i >= start && i < end)
      page.outcomes.push_back(entry.second);
    ++i;
  }
  if (end > storedStart)
    read("SELECT src,dst,status,detail,digest,revision,id FROM entries WHERE id BETWEEN ? AND ? ORDER BY id",
         std::max(start, storedStart) - storedStart, end - storedStart,
         [&](sqlite3_stmt *row) {
           auto entry = ReadOutcome(row);
           if (IsLocalMove() && size_t(sqlite3_column_int64(row, 6)) <= s.moveRoots)
             entry.detail = entry.detail.empty() ? "Selected entry." : "Selected entry. " + entry.detail;
           page.outcomes.push_back(std::move(entry));
         });
  return page;
}
} // namespace Listi
