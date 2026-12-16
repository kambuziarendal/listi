// SPDX-License-Identifier: MIT
#include "BulkRename.h"
#include "RestartRename.h"
#include "EmptyAttribute.h"
#include "JobSnapshot.h"
#include "MessageStore.h"
#include "RecoveryInventory.h"
#include <Application.h>
#include <FindDirectory.h>
#include <Path.h>
#include <cerrno>
#include <cstdarg>
#include <cstring>
#include <fs_attr.h>
#include <sys/statvfs.h>
#include <sys/wait.h>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fcntl.h>
#include <fstream>
#include <iterator>
#include <limits>
#include <stdexcept>
#include <string_view>
#include <sys/stat.h>
#include <unistd.h>

using namespace Listi;

namespace fs = std::filesystem;
namespace {
enum class Fault { None, LowSpace, JournalFull, CaptureRace, ReplacePublishedName, CancelVerify, ExitOnSecondPublish, ExitAfterCreate };
Fault fault = Fault::None;
bool atPublicCreate = false, validationRead = false;
int verificationFd = -1;
}

extern "C" int __real_fstatvfs(int, struct statvfs *);
extern "C" int __wrap_fstatvfs(int fd, struct statvfs *volume) {
  const auto result = __real_fstatvfs(fd, volume);
  if (!result && fault == Fault::LowSpace)
    volume->f_bavail = 0;
  return result;
}

extern "C" ssize_t __real_write(int, const void *, size_t);
extern "C" ssize_t __wrap_write(int fd, const void *bytes, size_t count) {
  if (fault == Fault::None || !count)
    return __real_write(fd, bytes, count);
  const std::string_view event(static_cast<const char *>(bytes), count);
  if (fault == Fault::JournalFull && event == "staged original-1\n") {
    errno = ENOSPC;
    return -1;
  }
  if (fault == Fault::ExitOnSecondPublish && event == "publishing original-2\n")
    _exit(41);
  return __real_write(fd, bytes, count);
}

extern "C" int __real_renameat(int, const char *, int, const char *);
extern "C" int __wrap_renameat(int from, const char *oldLeaf, int to, const char *leaf) {
  if (fault == Fault::CaptureRace && std::string_view(leaf) == "original-1") {
    if (__real_renameat(from, oldLeaf, from, "moved-by-concurrent-writer") ||
        __real_renameat(from, "competitor", from, oldLeaf))
      _exit(42);
  }
  return __real_renameat(from, oldLeaf, to, leaf);
}

extern "C" int __real_openat(int, const char *, int, ...);
extern "C" int __wrap_openat(int parent, const char *leaf, int flags, ...) {
  if (!(flags & O_CREAT))
    return __real_openat(parent, leaf, flags);
  va_list args;
  va_start(args, flags);
  const auto mode = va_arg(args, int);
  va_end(args);
  const auto fd = __real_openat(parent, leaf, flags, mode);
  if (atPublicCreate && fd >= 0 && (flags & O_EXCL) && std::string_view(leaf) == "first-new") {
    if (fault == Fault::ExitAfterCreate)
      _exit(41);
    if (fault == Fault::CancelVerify)
      verificationFd = fd;
    if (fault == Fault::ReplacePublishedName &&
        (__real_renameat(parent, leaf, parent, "displaced-exclusively-created-output") ||
         __real_renameat(parent, "competitor", parent, leaf)))
      _exit(42);
  }
  return fd;
}

extern "C" ssize_t __real_pread(int, void *, size_t, off_t);
extern "C" ssize_t __wrap_pread(int fd, void *bytes, size_t count, off_t offset) {
  const auto result = __real_pread(fd, bytes, count, offset);
  if (fault == Fault::CancelVerify && fd == verificationFd && result > 0)
    validationRead = true;
  return result;
}

namespace {
void Check(bool ok, const char *label) {
  printf("%s %s\n", ok ? "PASS" : "FAIL", label);
  if (!ok)
    throw std::runtime_error(label);
}
void Write(const std::string &path, const std::string &text) {
  std::ofstream file(path);
  if (!(file << text))
    throw std::runtime_error("Cannot write fixture: " + path);
}
std::string Read(const std::string &path) {
  std::ifstream file(path);
  return {std::istreambuf_iterator<char>(file), {}};
}
bool Exists(const std::string &path) {
  struct stat st;
  return lstat(path.c_str(), &st) == 0;
}
template <class F> bool Reject(F action) {
  try {
    action();
    return false;
  } catch (const std::runtime_error &) {
    return true;
  }
}
// Reproduce the proposed two-syscall protocol on real filesystem entries.
// The other writer's rename happens after the exclusive claim but before
// publication, even with the descriptor to the original claim still open.
void CheckPlaceholder(const std::string &folder) {
  const auto target = folder + "/reserved", source = folder + "/source";
  const auto other = folder + "/other";
  Write(source, "selected");
  Write(other, "other writer");
  const int claim = open(target.c_str(), O_CREAT | O_EXCL | O_WRONLY, 0600);
  Check(claim >= 0, "reserve an unused name exclusively");
  Check(rename(other.c_str(), target.c_str()) == 0 &&
            Read(target) == "other writer" &&
            rename(source.c_str(), target.c_str()) == 0 &&
            Read(target) == "selected",
        "an open O_EXCL claim cannot protect a competing rename");
  close(claim);
}

// Enumerate all assignments of three source names to five usable names
// and one unrelated occupied name. Verify the actual directory after every
// operation, including the unchanged rows of a mixed batch.
void CheckMappings(const std::string &folder) {
  if (mkdir(folder.c_str(), 0700))
    throw std::runtime_error("Cannot create mapping fixture");
  const std::array<std::string, 6> names{
      "été.txt", "blå", ".nom", "新", "two words.txt", "occupied"};
  const std::vector<std::string> sources{Join(folder, names[0]),
                                         Join(folder, names[1]),
                                         Join(folder, names[2])};
  const auto occupied = Join(folder, names[5]);
  for (size_t i = 0; i < sources.size(); ++i)
    Write(sources[i], std::to_string(i));
  Write(occupied, "keep");
  const auto snapshot = [&] {
    std::map<std::string, std::string> files;
    for (const auto &entry : std::filesystem::directory_iterator(folder))
      if (!entry.is_directory())
        files.emplace(entry.path().filename().string(), Read(entry.path().string()));
    return files;
  };
  const auto original = snapshot();
  for (size_t a = 0; a < names.size(); ++a) {
    for (size_t b = 0; b < names.size(); ++b) {
      for (size_t c = 0; c < names.size(); ++c) {
        BulkRenameOptions options;
        options.overrides = {{sources[0], names[a]}, {sources[1], names[b]},
                             {sources[2], names[c]}};
        const auto preview = PreviewBulkRename(FreezeBulkRename(folder, sources), options);
        const int changes = (a != 0) + (b != 1) + (c != 2);
        const bool valid = a < 5 && b < 5 && c < 5 &&
                           a != b && b != c && a != c && changes;
        const auto fail = [&] {
          throw std::runtime_error("Unexpected mapping result: " + names[a] +
                                   ", " + names[b] + ", " + names[c]);
        };
        if (preview.HasValidChanges() != valid)
          fail();
        if (a == 1 && b == 2 && c == 5 && preview.blocked != 3)
          fail();
        auto result = Run(preview.job, {});
        if (result.cancelled || result.bulkRenameRecoveryNeeded ||
            result.outcomes.size() != sources.size())
          fail();
        const std::array<size_t, 3> targets{a, b, c};
        if (!valid) {
          if (result.completed || result.errors.empty() || result.bulkRenameUndo ||
              snapshot() != original)
            fail();
          continue;
        }
        if (result.bulkRenameTargetsRejected || result.completed != changes || !result.errors.empty() || !result.bulkRenameUndo)
          fail();
        auto renamed = std::map<std::string, std::string>{{names[5], "keep"}};
        for (size_t i = 0; i < sources.size(); ++i) {
          renamed.emplace(names[targets[i]], std::to_string(i));
          const auto &outcome = result.outcomes[i];
          if (outcome.source != sources[i] ||
              outcome.destination != Join(folder, names[targets[i]]) ||
              outcome.status != (targets[i] == i ? "unchanged" : "published"))
            fail();
        }
        if (snapshot() != renamed)
          fail();
        const auto reversed = Run(*result.bulkRenameUndo, {});
        if (reversed.completed != changes || !reversed.errors.empty() ||
            reversed.bulkRenameUndo || snapshot() != original)
          fail();
      }
    }
  }
  for (const auto &source : sources)
    unlink(source.c_str());
  unlink(occupied.c_str());
  fs::remove_all(folder);
  Check(true, "216 mappings publish and undo valid swaps/chains, and reject invalid targets without mutation");
}
std::string Vault(const std::string &folder) {
  for (const auto &entry : fs::directory_iterator(folder))
    if (entry.is_directory() && entry.path().filename().string().rfind(".listi-bulk-", 0) == 0)
      return entry.path().string();
  throw std::runtime_error("Recovery directory not found");
}

void CheckNoArtifacts(const std::string &folder) {
  for (const auto &entry : fs::directory_iterator(folder))
    Check(entry.path().filename().string().rfind(".listi-bulk-", 0) != 0,
          "no bulk rename vault or local manifest remains");
  BPath settings;
  Check(find_directory(B_USER_SETTINGS_DIRECTORY, &settings) == B_OK &&
            settings.Append("Listi-recovery") == B_OK,
        "resolve shared recovery inventory");
  if (!fs::exists(settings.Path()))
    return;
  const auto prefix = Join(folder, ".listi-bulk-");
  for (const auto &entry : fs::directory_iterator(settings.Path())) {
    if (!entry.is_regular_file() || entry.path().filename().string().size() != 13)
      continue;
    std::string path;
    try {
      path = LoadMessageStore(entry.path(), true).GetString("path", "");
    } catch (const std::runtime_error &) {
      continue;
    }
    Check(path.rfind(prefix, 0) != 0, "shared recovery inventory has no record for the cleaned fixture");
  }
}

std::string CheckRecoveryRecord(const std::string &vault,
                                const std::string &reviewFolder) {
  BPath settings;
  Check(find_directory(B_USER_SETTINGS_DIRECTORY, &settings) == B_OK &&
            settings.Append("Listi-recovery") == B_OK,
        "resolve recovery settings from the reviewing process");
  for (const auto &entry : fs::directory_iterator(settings.Path())) {
    if (!entry.is_regular_file() || entry.path().filename().string().size() != 13)
      continue;
    BMessage message;
    try {
      message = LoadMessageStore(entry.path(), true);
    } catch (const std::runtime_error &) {
      continue;
    }
    if (message.GetString("path", "") != vault)
      continue;
    const auto copiedRecord = fs::path(reviewFolder) / entry.path().filename();
    fs::copy_file(entry.path(), copiedRecord);
    const auto review = ReviewRecovery(reviewFolder, RecoveryReview::CheckLocalPaths);
    Check(review.find(vault) != std::string::npos &&
              review.find("Recorded identity matches") != std::string::npos &&
              review == ReviewRecovery(reviewFolder, RecoveryReview::CheckLocalPaths),
          "reopening the journal from a separate process finds the recorded recovery directory");
    fs::remove(copiedRecord);
    fs::remove(entry.path());
    return Read(Join(vault, "manifest.txt"));
  }
  throw std::runtime_error("No matching recovery inventory record");
}

Job TwoFiles(const std::string &folder) {
  fs::create_directory(folder);
  const auto first = Join(folder, "first"), second = Join(folder, "second");
  Write(first, "first payload");
  Write(second, "second payload");
  BulkRenameOptions options;
  options.overrides = {{first, "first-new"}, {second, "second-new"}};
  const auto preview = PreviewBulkRename(FreezeBulkRename(folder, {first, second}), options);
  Check(preview.HasValidChanges(), "two-file preview accepts destination names");
  return preview.job;
}

void CheckRejectedDraft(const std::string &root) {
  const auto folder = Join(root, "rejected-draft");
  const auto job = TwoFiles(folder);
  const auto first = job.sources.at(0), second = job.sources.at(1);
  const auto occupied = Join(folder, "second-new");
  Write(occupied, "unselected claimant");
  const auto rejected = Run(job, {});
  Check(!rejected.completed && rejected.bulkRenameTargetsRejected &&
            rejected.bulkRenameRejectedSource == second && rejected.errors.size() == 1 &&
            rejected.errors[0].find("second-new") != std::string::npos &&
            !Exists(Join(folder, "first-new")) &&
            Read(occupied) == "unselected claimant" && Read(first) == "first payload" &&
            Read(second) == "second payload",
        "late occupied target rejects the plan without capturing either source");
  auto duplicate = job;
  duplicate.bulkNames[first] = duplicate.bulkNames[second];
  const auto grouped = Run(duplicate, {});
  Check(grouped.bulkRenameRejectedSource.empty() && grouped.outcomes.size() == 2 &&
            !grouped.outcomes[0].detail.empty() && !grouped.outcomes[1].detail.empty() &&
            !grouped.completed && grouped.errors.size() == 1,
        "two blocked targets preserve both reasons and do not single out a source");
  BulkRenameOptions options;
  options.overrides = job.bulkNames;
  Check(BulkRenameRecoverySummary(rejected).empty(),
        "early target refusal is not a partial publication");
  const auto restored = PreviewBulkRename(job, options);
  Check(restored.blocked == 1 && !restored.HasValidChanges() &&
            restored.rows[0].after == "first-new" && restored.rows[1].after == "second-new",
        "submitted names stay bound to the frozen rows while the occupied target is blocked");
  options.overrides[second] = "second-corrected";
  Check(PreviewBulkRename(job, options).HasValidChanges(),
        "correcting the blocked row creates a fresh valid preview, not an automatic job");
  Write(first, "edited bytes in original inode");
  Check(!PreviewBulkRename(job, options).HasValidChanges() && Read(occupied) == "unselected claimant",
        "editing another source cannot silently authorize a new revision for retry");
}

void CheckInterrupted(const std::string &root, Fault mode, const std::string &fixture) {
  const auto folder = Join(root, fixture);
  const auto job = TwoFiles(folder);
  const auto child = fork();
  Check(child >= 0, "fork native interruption fixture");
  if (!child) {
    fault = mode;
    Hooks hooks;
    hooks.progress = [&](const std::string &path, uint64_t) {
      if (path == Join(folder, "first-new"))
        atPublicCreate = true;
    };
    Run(job, hooks);
    _exit(2);
  }
  int status = 0;
  Check(waitpid(child, &status, 0) == child && WIFEXITED(status) && WEXITSTATUS(status) == 41,
        "worker stops at the selected native transaction boundary");
  const auto vault = Vault(folder);
  const auto manifest = CheckRecoveryRecord(vault, Join(root, "review"));
  Check(Read(Join(vault, "original-1")) == "first payload" &&
            manifest.find("staging original-1\n") != std::string::npos &&
            !Exists(Join(folder, "first")) && !Exists(Join(folder, "second-new")),
        "fresh readback finds the original payload and the preceding durable intent");
  Check(Read(Join(vault, "original-2")) == "second payload" &&
            !Exists(Join(folder, "second")) &&
            Exists(Join(folder, "first-new")) &&
            Read(Join(folder, "first-new")) ==
                (mode == Fault::ExitAfterCreate ? "" : "first payload"),
        "fresh process distinguishes created and verified publications without guessing where originals went");
  const bool recordedPublish = manifest.find("published original-1 ") != std::string::npos;
  Check(recordedPublish == (mode == Fault::ExitOnSecondPublish),
        "durable ledger never reports the first publication as verified too early");
  const auto retry = Run(job, {});
  Check(!retry.completed && !retry.errors.empty() &&
            Read(Join(vault, "original-1")) == "first payload" &&
            Read(Join(vault, "manifest.txt")) == manifest,
        "a stale blind retry after interruption never consumes or changes the retained recovery files");
}

void CheckOccupiedRecoverySlot(const std::string &root) {
  const auto folder = Join(root, "occupied-recovery-slot");
  const auto job = TwoFiles(folder);
  const auto first = Join(folder, "first");
  Hooks hooks;
  hooks.progress = [&](const std::string &path, uint64_t) {
    if (path == first) {
      const auto slot = Join(Vault(folder), "original-1");
      Check(!Exists(slot), "first recovery slot starts vacant");
      Write(slot, "other writer");
    }
  };
  const auto result = Run(job, hooks);
  const auto vault = Vault(folder);
  Check(!result.completed && result.completedRoots.empty() && !result.errors.empty() &&
            !result.bulkRenameUndo && !result.bulkRenameTargetsRejected && result.bulkRenameRecoveryNeeded &&
            result.outcomes.at(0).status == "unprocessed" &&
            result.outcomes.at(0).detail.find("original-1") != std::string::npos,
        "an occupied recovery slot stops the batch before capture without offering Undo");
  Check(Read(first) == "first payload" && Read(Join(folder, "second")) == "second payload" &&
            Read(Join(vault, "original-1")) == "other writer" &&
            !Exists(Join(folder, "first-new")) && !Exists(Join(folder, "second-new")),
        "both sources and the competing recovery file survive without publication");
  const auto manifest = CheckRecoveryRecord(vault, Join(root, "review"));
  Check(!manifest.empty() && manifest.find("staging original-1\n") == std::string::npos,
        "the retained manifest does not claim the competing slot");
}

void CheckRacesAndCancellation(const std::string &root) {
  auto folder = Join(root, "capture-race");
  auto job = TwoFiles(folder);
  Write(Join(folder, "competitor"), "do not delete");
  fault = Fault::CaptureRace;
  const auto captured = Run(job, {});
  fault = Fault::None;
  auto vault = Vault(folder);
  Check(!captured.completed && !captured.bulkRenameTargetsRejected && captured.bulkRenameRecoveryNeeded &&
            captured.outcomes[0].status == "captured-unexpected-entry" &&
            Read(Join(vault, "original-1")) == "do not delete" &&
            Read(Join(folder, "moved-by-concurrent-writer")) == "first payload" &&
            Read(Join(folder, "second")) == "second payload",
        "late source substitution is retained, never discarded or published");
  Check(BulkRenameRecoverySummary(captured) == "batch incomplete; no confirmed publication",
        "capture uncertainty does not count as destination publication");
  CheckRecoveryRecord(vault, Join(root, "review"));

  folder = Join(root, "destination-race");
  job = TwoFiles(folder);
  Hooks hooks;
  hooks.progress = [&](const std::string &path, uint64_t) {
    if (path == Join(folder, "second-new"))
      Write(path, "competing destination");
  };
  const auto collided = Run(job, hooks);
  vault = Vault(folder);
  Check(!collided.completed && !collided.bulkRenameTargetsRejected && !collided.bulkRenameUndo && collided.bulkRenameRecoveryNeeded &&
            collided.outcomes[0].status == "published" &&
            collided.outcomes[1].status == "restored" &&
            Read(Join(folder, "first-new")) == "first payload" &&
            Read(Join(folder, "second-new")) == "competing destination" &&
            Read(Join(folder, "first")) == "first payload" &&
            Read(Join(folder, "second")) == "second payload" &&
            Read(Join(vault, "original-1")) == "first payload" &&
            Read(Join(vault, "original-2")) == "second payload",
        "exclusive publication never overwrites a competing destination, even after an earlier row was published");
  Check(BulkRenameRecoverySummary(collided) == "batch incomplete; 1 destination published",
        "a verified publication is counted once; restoration does not complete another row");
  CheckRecoveryRecord(vault, Join(root, "review"));

  folder = Join(root, "rollback-original-is-reoccupied");
  job = TwoFiles(folder);
  BulkRenameOptions swap;
  swap.overrides = {{Join(folder, "first"), "second"}, {Join(folder, "second"), "first"}};
  job = PreviewBulkRename(FreezeBulkRename(folder, job.sources), swap).job;
  unsigned calls = 0;
  hooks.progress = [&](const std::string &path, uint64_t) {
    if (++calls == 3)
      Write(path, "replacement in old name");
  };
  const auto occupiedOriginal = Run(job, hooks);
  vault = Vault(folder);
  Check(!occupiedOriginal.completed && occupiedOriginal.bulkRenameRecoveryNeeded &&
            occupiedOriginal.outcomes[0].status == "restored" &&
            Read(Join(folder, "first")) == "first payload" &&
            Read(Join(folder, "second")) == "replacement in old name" &&
            Read(Join(vault, "original-2")) == "second payload",
        "rollback restores a free name but preserves the competitor and retains the original when its old name was reoccupied");
  CheckRecoveryRecord(vault, Join(root, "review"));

  folder = Join(root, "publication-replaced-during-write");
  job = TwoFiles(folder);
  Write(Join(folder, "competitor"), "keep my bytes");
  fault = Fault::ReplacePublishedName;
  hooks.progress = [&](const std::string &path, uint64_t) {
    atPublicCreate = path == Join(folder, "first-new");
  };
  const auto replaced = Run(job, hooks);
  fault = Fault::None;
  atPublicCreate = false;
  vault = Vault(folder);
  Check(!replaced.completed && replaced.bulkRenameRecoveryNeeded &&
            replaced.outcomes[0].status == "publication-unconfirmed" &&
            Read(Join(folder, "first-new")) == "keep my bytes" &&
            Read(Join(folder, "displaced-exclusively-created-output")) == "first payload" &&
            Read(Join(vault, "original-1")) == "first payload",
        "replacing the public name after exclusive creation cannot redirect writes or trigger deletion of a competitor");
  Check(BulkRenameRecoverySummary(replaced) == "batch incomplete; 1 publication unconfirmed",
        "exclusive creation without verified publication is not reported as published");
  CheckRecoveryRecord(vault, Join(root, "review"));

  folder = Join(root, "cancel");
  job = TwoFiles(folder);
  hooks = {};
  hooks.proceed = [] { return false; };
  const auto before = Run(job, hooks);
  Check(before.cancelled && !before.bulkRenameRecoveryNeeded &&
            Read(Join(folder, "first")) == "first payload" &&
            Read(Join(folder, "second")) == "second payload" &&
            !Exists(Join(folder, "first-new")),
        "cancelling before work leaves original names and bytes untouched");
  bool cancelled = false;
  hooks.proceed = [&] { return !cancelled; };
  hooks.progress = [&](const std::string &path, uint64_t) {
    cancelled = path == Join(folder, "second");
  };
  const auto after = Run(job, hooks);
  Check(after.cancelled && !after.completed && !after.bulkRenameRecoveryNeeded &&
            after.outcomes[0].status == "restored" &&
            Read(Join(folder, "first")) == "first payload" &&
            Read(Join(folder, "second")) == "second payload" &&
            !Exists(Join(folder, "first-new")),
        "cancelling after first capture restores the original and leaves the next source alone");
  CheckNoArtifacts(folder);

  folder = Join(root, "cancel-before-first-publication");
  job = TwoFiles(folder);
  cancelled = false;
  hooks.progress = [&](const std::string &path, uint64_t) {
    cancelled = path == Join(folder, "first-new");
  };
  const auto beforePublication = Run(job, hooks);
  Check(beforePublication.cancelled && !beforePublication.bulkRenameRecoveryNeeded &&
            Read(Join(folder, "first")) == "first payload" &&
            Read(Join(folder, "second")) == "second payload",
        "cancel immediately before publication restores every captured original");
  CheckNoArtifacts(folder);
}

void CheckRecoverableFaults(const std::string &root) {
  std::string folder = Join(root, "known-low-space");
  auto job = TwoFiles(folder);
  fault = Fault::LowSpace;
  const auto noSpace = Run(job, {});
  fault = Fault::None;
  Check(!noSpace.completed && !noSpace.errors.empty() && !noSpace.bulkRenameRecoveryNeeded &&
            noSpace.errors.front().find("Not enough free space") != std::string::npos &&
            Read(Join(folder, "first")) == "first payload" &&
            Read(Join(folder, "second")) == "second payload" &&
            !Exists(Join(folder, "first-new")),
        "known insufficient free space refuses before mutation");
  CheckNoArtifacts(folder);

  folder = Join(root, "journal-full");
  job = TwoFiles(folder);
  fault = Fault::JournalFull;
  const auto blockedJournal = Run(job, {});
  fault = Fault::None;
  Check(!blockedJournal.completed && !blockedJournal.errors.empty() &&
            !blockedJournal.bulkRenameRecoveryNeeded &&
            blockedJournal.outcomes[0].status == "restored" &&
            blockedJournal.outcomes[1].status == "unprocessed" &&
            Read(Join(folder, "first")) == "first payload" &&
            Read(Join(folder, "second")) == "second payload" &&
            !Exists(Join(folder, "first-new")),
        "failed post-capture journal write restores the first original without a fresh journal write");
  CheckNoArtifacts(folder);

  for (const bool duringVerification : {false, true}) {
    folder = Join(root, duringVerification ? "cancel-in-readback" : "cancel-in-copy");
    job = TwoFiles(folder);
    const auto original = Join(folder, "first"), target = Join(folder, "first-new");
    const std::string large(4 * 65536, 'L');
    Write(original, large);
    BulkRenameOptions options;
    options.overrides = job.bulkNames;
    job = PreviewBulkRename(FreezeBulkRename(folder, job.sources), options).job;
    Hooks hooks;
    bool cancel = false;
    if (duringVerification)
      fault = Fault::CancelVerify;
    hooks.proceed = [&] { return !cancel && !validationRead; };
    hooks.progress = [&](const std::string &path, uint64_t size) {
      atPublicCreate = path == target;
      if (atPublicCreate && !duringVerification && size)
        cancel = true;
    };
    const auto partial = Run(job, hooks);
    fault = Fault::None;
    atPublicCreate = validationRead = false;
    verificationFd = -1;
    const auto vault = Vault(folder);
    Check(partial.cancelled && !partial.completed && partial.bulkRenameRecoveryNeeded &&
              partial.outcomes[0].status == "publication-unconfirmed" &&
              partial.outcomes[0].detail.find("Original restored") != std::string::npos &&
              partial.outcomes[1].status == "restored" &&
              Read(original) == large && Read(Join(folder, "second")) == "second payload" &&
              Read(target) == (duringVerification ? large : large.substr(0, 65536)) &&
              !Exists(Join(folder, "second-new")),
          duringVerification ? "cancel during independent readback is observed and restores originals"
                             : "cancel during a real multi-chunk write restores originals without touching the public target");
    CheckRecoveryRecord(vault, Join(root, "review"));
  }
}

void CheckMetadataAndUndo(const std::string &root) {
  const auto folder = Join(root, "verification");
  auto job = TwoFiles(folder);
  const auto original = Join(folder, "first"), renamed = Join(folder, "first-new"),
             second = Join(folder, "second"), secondRenamed = Join(folder, "second-new");
  const int fd = open(original.c_str(), O_RDWR);
  const std::string data(30001, '\x7f');
  const int32 size = data.size();
  Check(fd >= 0 && fs_write_attr(fd, "listi:typed", B_INT32_TYPE, 0, &size, sizeof(size)) == sizeof(size) &&
            fs_write_attr(fd, "listi:data", B_RAW_TYPE, 0, data.data(), data.size()) == ssize_t(data.size()) &&
            fchmod(fd, 0640) == 0,
        "create typed and externally stored BFS attribute fixtures");
  RestoreEmptyAttribute(fd, "listi:empty", B_RAW_TYPE);
  const timespec modification[] = {{0, UTIME_OMIT}, {1697498873, 2815000}};
  Check(futimens(fd, modification) == 0, "set known source modification time");
  struct stat before{};
  Check(fstat(fd, &before) == 0 && close(fd) == 0, "capture original metadata");
  const auto stale = Run(job, {});
  Check(!stale.completed && !stale.errors.empty() && !stale.bulkRenameRecoveryNeeded &&
            Exists(original) && !Exists(renamed),
        "same-inode file metadata changed since preview blocks Apply before mutation");
  BulkRenameOptions options;
  options.overrides = job.bulkNames;
  job = PreviewBulkRename(FreezeBulkRename(folder, {original, second}), options).job;
  const auto result = Run(DecodeJob(EncodeJob(job, 'brrt')), {});
  Check(result.completed == 2 && result.errors.empty() && result.bulkRenameUndo &&
            Read(renamed) == "first payload" && Read(secondRenamed) == "second payload" &&
            !Exists(original) && !Exists(second),
        "decoded preview executes through Run and both destination bytes match independently");
  const auto checkpoint = Join(root, "clean-close-inverse");
  {
    RestartRename owner;
    Check(!owner.Take(checkpoint), "fresh owner has no restart authority");
    owner.Save(*result.bulkRenameUndo);
    RestartRename other;
    Check(!other.Take(checkpoint), "another active owner cannot adopt the saved inverse");
  }
  {
    RestartRename next;
    const auto restored = next.Take(checkpoint);
    Check(restored && restored->sources == result.bulkRenameUndo->sources &&
              restored->bulkNames == result.bulkRenameUndo->bulkNames &&
              restored->bulkFingerprints.at(renamed).rootStamp ==
                  result.bulkRenameUndo->bulkFingerprints.at(renamed).rootStamp &&
              restored->bulkFingerprints.at(secondRenamed).contents ==
                  result.bulkRenameUndo->bulkFingerprints.at(secondRenamed).contents,
          "one restart recovers the verified mapping and frozen revision guards");
  }
  {
    RestartRename again;
    Check(!again.Take(checkpoint), "a claimed inverse is never read from disk twice");
    again.Save(*result.bulkRenameUndo);
  }
  Write(checkpoint, "truncated");
  {
    RestartRename damaged;
    bool recovered = false;
    try { recovered = damaged.Take(checkpoint).has_value(); } catch (const std::runtime_error &) {}
    Check(!recovered && Read(renamed) == "first payload", "damaged checkpoint grants no action");
  }
  const auto verify = [&](const std::string &path) {
    const int opened = open(path.c_str(), O_RDONLY);
    int32 typed = 0;
    attr_info info{};
    std::string copied(data.size(), 0);
    struct stat after{};
    Check(opened >= 0 && !fstat(opened, &after) && after.st_mode == before.st_mode &&
              after.st_uid == before.st_uid && after.st_gid == before.st_gid &&
              after.st_mtim.tv_sec == before.st_mtim.tv_sec &&
              after.st_mtim.tv_nsec == before.st_mtim.tv_nsec &&
              after.st_crtim.tv_sec == before.st_crtim.tv_sec &&
              after.st_crtim.tv_nsec == before.st_crtim.tv_nsec &&
              !fs_stat_attr(opened, "listi:typed", &info) && info.type == B_INT32_TYPE &&
              info.size == sizeof(typed) &&
              fs_read_attr(opened, "listi:typed", B_INT32_TYPE, 0, &typed, sizeof(typed)) == sizeof(typed) &&
              typed == size && !fs_stat_attr(opened, "listi:data", &info) &&
              info.type == B_RAW_TYPE && info.size == ssize_t(data.size()) &&
              fs_read_attr(opened, "listi:data", B_RAW_TYPE, 0, copied.data(), copied.size()) == ssize_t(data.size()) &&
              copied == data && !fs_stat_attr(opened, "listi:empty", &info) &&
              info.type == B_RAW_TYPE && info.size == 0 && !close(opened),
          "independent reopening verifies exact timestamps, ownership, mode and typed attribute contents");
  };
  verify(renamed);
  CheckNoArtifacts(folder);

  Write(original, "do not overwrite");
  const auto occupied = Run(*result.bulkRenameUndo, {});
  Check(!occupied.completed && !occupied.errors.empty() && !occupied.bulkRenameRecoveryNeeded &&
            Read(original) == "do not overwrite" && Read(renamed) == "first payload",
        "Undo never overwrites an original name reoccupied by another file");
  fs::remove(original);
  const auto undone = Run(*result.bulkRenameUndo, {});
  Check(undone.completed == 2 && undone.errors.empty() && !Exists(renamed) &&
            Read(original) == "first payload" && Read(second) == "second payload",
        "Undo revalidates and can retry once the competing original name is vacant");
  verify(original);
  CheckNoArtifacts(folder);
  auto reapplied = Run(PreviewBulkRename(FreezeBulkRename(folder, {original, second}), options).job, {});
  Check(reapplied.bulkRenameUndo.has_value(), "a new verified batch offers a fresh Undo");
  Write(secondRenamed, "new user edit");
  const auto changed = Run(*reapplied.bulkRenameUndo, {});
  Check(!changed.completed && !changed.errors.empty() && !changed.bulkRenameRecoveryNeeded &&
            changed.bulkRenameRejectedSource == secondRenamed && changed.outcomes.size() == 2 &&
            changed.outcomes[0].status == "unprocessed" && changed.outcomes[0].detail.empty() &&
            changed.outcomes[1].status == "unprocessed" && !changed.outcomes[1].detail.empty() &&
            Read(renamed) == "first payload" && Read(secondRenamed) == "new user edit" && !Exists(original),
        "Undo identifies the second edited source without processing either row");
}

void CheckCaseNames(const std::string &root) {
  const auto folder = Join(root, "case");
  auto job = TwoFiles(folder);
  const auto lower = Join(folder, "first"), upper = Join(folder, "FIRST");
  BulkRenameOptions options;
  options.overrides = {{lower, "FIRST"}};
  const auto preview = PreviewBulkRename(job, options);
  Check(!Exists(upper) && preview.HasValidChanges(), "BFS resolves differently cased names independently");
  const auto applied = Run(preview.job, {});
  Check(applied.completed == 1 && applied.bulkRenameUndo && !Exists(lower) &&
            Read(upper) == "first payload" && Read(Join(folder, "second")) == "second payload",
        "BFS case-only rename publishes the exact requested spelling");
  options.overrides = {{Join(folder, "second"), "FIRST"}};
  Check(!PreviewBulkRename(FreezeBulkRename(folder, {upper, Join(folder, "second")}), options).HasValidChanges(),
        "BFS refuses an exactly occupied target even when one name differs only by case");
  const auto undone = Run(*applied.bulkRenameUndo, {});
  Check(undone.completed == 1 && Exists(lower) && !Exists(upper), "Undo restores case exactly");
  const auto second = Join(folder, "second");
  options.overrides = {{lower, "CaSe"}, {second, "case"}};
  const auto distinct = Run(PreviewBulkRename(FreezeBulkRename(folder, {lower, second}), options).job, {});
  Check(distinct.completed == 2 && Read(Join(folder, "CaSe")) == "first payload" &&
            Read(Join(folder, "case")) == "second payload",
        "BFS accepts both spellings when they name different destinations");
}
} // namespace

int main() {
  BApplication app("application/x-vnd.Listi-BulkRenameTests");
  char temp[] = "/boot/home/listi-bulk-tests-XXXXXX";
  if (!mkdtemp(temp))
    return 2;
  const std::string root(temp), folder = root + "/entries";
  try {
    CheckPlaceholder(root);
    CheckMappings(root + "/mappings");
    CheckMetadataAndUndo(root);
    CheckCaseNames(root);
    CheckRejectedDraft(root);
    Check(mkdir(Join(root, "review").c_str(), 0700) == 0, "create private recovery review fixture");
    CheckOccupiedRecoverySlot(root);
    CheckRacesAndCancellation(root);
    CheckRecoverableFaults(root);
    CheckInterrupted(root, Fault::ExitOnSecondPublish, "interrupted-after-publish");
    CheckInterrupted(root, Fault::ExitAfterCreate, "interrupted-after-exclusive-create");
    if (mkdir(folder.c_str(), 0700))
      throw std::runtime_error("Cannot create fixture directory");
    const auto a = folder + "/find find.txt", b = folder + "/find folder.v1",
               c = folder + "/.link";
    Write(a, "asset");
    if (mkdir(b.c_str(), 0700) || symlink("missing", c.c_str()))
      throw std::runtime_error("Cannot create folder or symbolic link fixture");
    const auto batch = FreezeBulkRename(folder, {b, a, c});
    Check(Reject([&] { FreezeBulkRename(folder, {a}); }) &&
              Reject([&] { FreezeBulkRename(folder, {a, a}); }) &&
              Reject([&] { FreezeBulkRename(folder, {a, root + "/other"}); }) &&
              Reject([&] { FreezeBulkRename("sftp://example.invalid", {a, b}); }),
          "bulk selection requires distinct sibling entries in a local folder");
    const auto unchanged = PreviewBulkRename(batch, {});
    Check(!unchanged.HasValidChanges() && unchanged.changed == 0 &&
              unchanged.rows.size() == 3,
          "a preview without changes cannot be applied");

    BulkRenameOptions options;
    options.search = "find";
    options.replacement = "æ";
    options.prefix = "Pre ";
    options.suffix = " end";
    options.number = true;
    options.start = 4;
    options.digits = 2;
    const auto preview = PreviewBulkRename(batch, options);
    Check(!preview.HasValidChanges() && preview.blocked == 2 && preview.rows[0].after == "Pre æ folder.v1 end 04" &&
              preview.rows[1].after == "Pre æ æ end 05.txt" &&
              preview.rows[2].after == "Pre .link end 06",
          "all rules compose in frozen order without changing file extensions");
    Check(Exists(a) && Exists(b) && Exists(c),
          "preview does not modify files, folders or symlinks");

    BulkRenameOptions dates;
    dates.prefix = "{mtime}-";
    dates.suffix = "-{mtime}";
    Check(PreviewBulkRename(batch, dates).rows[1].after == "{mtime}-find find-{mtime}.txt",
          "date syntax stays literal unless enabled");
    dates.expandDate = true;
    auto dated = PreviewBulkRename(batch, dates);
    Check(dated.blocked == 2 && dated.rows[1].error.empty() &&
              dated.rows[0].error.find("date unavailable") != std::string::npos &&
              dated.rows[2].error.find("date unavailable") != std::string::npos,
          "a folder and dangling link cannot supply the required regular-file date");
    dates.overrides[b] = Leaf(b);
    dates.overrides[c] = ".link";
    dates.overrides[a] = "{mtime}-manual.txt";
    dated = PreviewBulkRename(batch, dates);
    Check(dated.HasValidChanges() && dated.rows[1].after == "{mtime}-manual.txt",
          "per-row overrides are exact names, even with a date token");

    BulkRenameOptions wideNumber;
    wideNumber.number = true;
    wideNumber.start = std::numeric_limits<unsigned>::max();
    const auto wide = PreviewBulkRename(batch, wideNumber);
    const auto next = uint64_t(wideNumber.start) + 1;
    Check(!wide.HasValidChanges() && wide.blocked == 2 &&
              wide.rows[1].after == "find find " + std::to_string(next) + ".txt",
          "numbering continues past the largest starting number without wrapping");

    options.prefix = "/";
    Check(!PreviewBulkRename(batch, options).HasValidChanges(),
          "invalid new name blocks the full batch");
    options.prefix = std::string(260, 'x');
    Check(!PreviewBulkRename(batch, options).HasValidChanges(),
          "overlong name blocks the full batch");

    const auto x = folder + "/filex", y = folder + "/filexx";
    Write(x, "x");
    Write(y, "y");
    BulkRenameOptions collapse;
    collapse.search = "x";
    auto collision = PreviewBulkRename(FreezeBulkRename(folder, {x, y}),
                                       collapse);
    Check(!collision.HasValidChanges() && collision.blocked == 2,
          "duplicate generated name blocks both rows");
    collapse.replacement = "xx";
    collision = PreviewBulkRename(FreezeBulkRename(folder, {x, y}), collapse);
    Check(collision.HasValidChanges() && collision.changed == 2,
          "preview accepts a chain ending at an unused name");
    auto queued = DecodeJob(EncodeJob(collision.job, 'brrt'));
    Check(queued.bulkSourceStamps == collision.job.bulkSourceStamps, "validated source stamps survive enqueue encoding");
    queued.bulkSourceStamps.clear();
    for (auto action : {Action::BulkRename, Action::UndoBulkRename}) {
      queued.action = action;
      const auto result = Run(queued, {});
      Check(result.completed == 0 && !result.bulkRenameUndo &&
                !result.bulkRenameRecoveryNeeded &&
                !result.errors.empty() &&
                result.outcomes.size() == queued.sources.size(),
            "legacy apply without a preview revision and externally submitted undo are refused");
      for (const auto &row : result.outcomes)
        Check(row.status == "unprocessed", "a refused rename reports no modification");
    }
    const auto oldA = a + ".old";
    if (rename(a.c_str(), oldA.c_str()))
      throw std::runtime_error("Cannot move fixture source");
    Write(a, "new entry");
    Check(!PreviewBulkRename(batch, {}).rows[1].error.empty() &&
              Reject([&] { FreezeBulkRename(folder, batch.sources, batch.expectedSources); }),
          "preview and selection still reject a changed source identity");
    std::filesystem::remove_all(root);
  } catch (const std::exception &error) {
    fprintf(stderr, "%s\nFixtures kept at %s\n", error.what(), temp);
    return 1;
  }
  return 0;
}
