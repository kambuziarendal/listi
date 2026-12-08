// SPDX-License-Identifier: MIT
// Application-level return values on a disposable local filesystem only.
#include "FileOperation.h"
#include "JobReportStore.h"
#include <algorithm>
#include <cstdarg>
#include <cstring>
#include <cerrno>
#include <filesystem>
#include <fcntl.h>
#include <fstream>
#include <iostream>
#include <sys/stat.h>
#include <unistd.h>

namespace fs = std::filesystem;
using namespace Listi;
namespace {
enum class Trial { Success, IdentityFailure, ShortWrite };
Trial trial = Trial::Success;
int claimed = -1;
bool faultDelivered = false, prefixWritten = false, claimBeforeReplacement = false;
constexpr char finalName[] = "payload (2)";

std::string Read(const fs::path &path) {
  std::ifstream f(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(f), {}};
}

void Require(bool ok, const char *message) {
  if (!ok)
    throw std::runtime_error(message);
}
}

extern "C" int __real_openat(int, const char *, int, ...);
extern "C" int __wrap_openat(int parent, const char *name, int flags, ...) {
  if (!(flags & O_CREAT))
    return __real_openat(parent, name, flags);
  va_list ap;
  va_start(ap, flags);
  int mode = va_arg(ap, int);
  va_end(ap);
  if (claimBeforeReplacement && (flags & O_EXCL) && !strcmp(name, "occupied")) {
    claimBeforeReplacement = false;
    int outside = __real_openat(parent, name, O_CREAT | O_EXCL | O_WRONLY, 0600);
    Require(outside >= 0 && write(outside, "outside", 7) == 7 && close(outside) == 0,
            "outside file arrives between capture and exclusive publication");
  }
  int fd = __real_openat(parent, name, flags, mode);
  if ((flags & O_EXCL) && !strcmp(name, finalName))
    claimed = fd;
  return fd;
}
extern "C" int __real_fstat(int, struct stat *);
extern "C" int __wrap_fstat(int fd, struct stat *st) {
  if (fd == claimed && fd >= 0 && trial == Trial::IdentityFailure && !faultDelivered) {
    faultDelivered = true;
    errno = EIO;
    return -1;
  }
  return __real_fstat(fd, st);
}
extern "C" ssize_t __real_write(int, const void *, size_t);
extern "C" ssize_t __wrap_write(int fd, const void *data, size_t size) {
  if (fd == claimed && fd >= 0 && trial == Trial::ShortWrite && !faultDelivered) {
    if (!prefixWritten) {
      auto result = __real_write(fd, data, std::min(size, size_t(5)));
      prefixWritten = result == 5;
      return result;
    }
    faultDelivered = true;
    errno = EIO;
    return -1;
  }
  return __real_write(fd, data, size);
}

void CheckLateBackupCollision() {
  char path[] = "/boot/home/Listi-backup-receipt-XXXXXX";
  Require(mkdtemp(path) != nullptr, "create private backup fixture");
  const auto root = fs::canonical(path), out = root / "out", source = root / "occupied";
  fs::create_directory(out);
  const auto target = out / "occupied";
  std::ofstream(source) << "incoming";
  std::ofstream(target) << "old";
  int old = open(target.c_str(), O_RDWR);
  Require(old >= 0, "outside descriptor for the previous revision");
  fs::path snapshot;
  Hooks hooks;
  hooks.report = std::make_shared<JobReportStore>();
  hooks.copyConflict = [&](const CopyConflict &question) {
    Require(question.offerBackup && question.destination == target.string(), "scoped backup offer");
    if (!question.verifiedBackup.empty()) {
      snapshot = question.verifiedBackup;
      Require(Read(snapshot) == "old" && Read(target) == "old", "verified before capture");
      std::ofstream(snapshot.parent_path().parent_path() / "occupied") << "unrelated in backup folder";
      claimBeforeReplacement = true;
    }
    return Decision::BackupReplace;
  };
  const auto result = Run({Action::Copy, {source.string()}, out.string()}, hooks);
  hooks.report->Seal();
  const auto receipt = hooks.report->Page(0, 10);
  Require(!snapshot.empty() && !claimBeforeReplacement && result.completed == 0 &&
          receipt.errors.size() == 1 && receipt.outcomes.size() == 1, "late arrival stops replacement");
  const auto &row = receipt.outcomes.front();
  Require(row.status == "partial" && row.detail.find(snapshot.string()) != std::string::npos &&
          row.detail.find("already exists") != std::string::npos,
          "receipt identifies the backup and unsuccessful publication");
  fs::path held;
  for (const auto &entry : fs::directory_iterator(snapshot.parent_path().parent_path()))
    if (entry.is_directory() && entry.path().filename().string().find("Original-") == 0)
      held = entry.path() / "occupied";
  Require(!held.empty() && Read(snapshot.parent_path().parent_path() / "occupied") ==
          "unrelated in backup folder", "user-added entry in visible backup folder is untouched");
  Require(Read(held) == "old" && Read(target) == "outside" && Read(source) == "incoming",
          "publication did not overwrite the outside file");
  Require(pwrite(old, "new", 3, 0) == 3 && close(old) == 0 && Read(held) == "new" &&
          Read(snapshot) == "old" && Read(target) == "outside", "verified snapshot is independent");
  std::cout << "PASS backup: late exclusive collision and external writer after capture\n";
  fs::remove_all(root);
}

int main() {
  CheckLateBackupCollision();
  const std::string payload = "complete original file";
  for (const Trial mode : {Trial::IdentityFailure, Trial::ShortWrite, Trial::Success}) {
    char path[] = "/boot/home/Listi-publication-receipt-XXXXXX";
    Require(mkdtemp(path) != nullptr, "create fixture");
    const auto root = fs::canonical(path), out = root / "out";
    fs::create_directory(out);
    const auto source = root / "payload", neighbor = out / "payload", final = out / finalName;
    std::ofstream(source) << payload;
    std::ofstream(neighbor) << "original neighbor";
    Hooks hooks;
    hooks.report = std::make_shared<JobReportStore>();
    hooks.copyConflict = [](const CopyConflict &) { return Decision::KeepBoth; };
    claimed = -1;
    prefixWritten = faultDelivered = false;
    trial = mode;
    auto result = Run({Action::Move, {source.string()}, out.string()}, hooks);
    claimed = -1;
    hooks.report->Seal();
    auto receipt = hooks.report->Page(0, 10);
    Require(!receipt.incomplete && receipt.outcomes.size() == 1, "reopen per-job receipt");
    const auto &row = receipt.outcomes.front();
    Require(row.source == source.string() && row.destination == final.string(), "exact paths");
    Require(Read(neighbor) == "original neighbor", "unchanged neighbor");
    if (mode == Trial::Success) {
      Require(result.completed == 1 && receipt.errors.empty() && !fs::exists(source) &&
              Read(final) == payload && result.firstUnconfirmedStage.empty(), "ordinary move");
    } else {
      const fs::path stage = result.firstUnconfirmedStage;
      Require(faultDelivered && result.completed == 0 && receipt.errors.size() == 1, "failed exactly once");
      Require(row.status == "partial" && row.detail.find(final.string()) != std::string::npos &&
              !stage.empty() && row.detail.find(stage.string()) != std::string::npos &&
              row.detail.find(strerror(EIO)) != std::string::npos, "partial receipt with error and both names");
      Require(stage.parent_path() == out && stage.filename().string().rfind(".listi-copy-", 0) == 0 &&
              Read(stage) == payload && Read(source) == payload, "verified recovery data and intact original");
      Require(fs::is_regular_file(final) && Read(final) == (prefixWritten ? "compl" : ""),
              "observed final file, not inferred from the error");
    }
    std::cout << "PASS " << (mode == Trial::IdentityFailure ? "first fstat EIO" :
                             mode == Trial::ShortWrite ? "short write then EIO" : "ordinary move")
              << ": " << row.status << " " << row.detail << '\n';
    fs::remove_all(root);
  }
}
