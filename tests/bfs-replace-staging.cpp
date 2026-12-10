// SPDX-License-Identifier: MIT
// Verify that compare-and-replace claims the freed destination name with an
// exclusive create, so a file that appears there concurrently is never
// overwritten. A rename cannot promise this on Haiku.
#include "ComparedCopyJob.h"
#include "Sha256.h"
#include <cstdarg>
#include <fcntl.h>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <sys/stat.h>
#include <unistd.h>

using namespace Listi;
namespace fs = std::filesystem;

namespace {
// Leaf name being watched for an O_CREAT|O_EXCL open (the PublishNewFile path).
std::string watchedLeaf;
// The verified backup reuses the leaf name, so match the directory as well.
struct stat watchedDir{};
// Exclusive creations of the final destination leaf.
int exclusiveCreations = 0;
// Create another file at the destination just before Listi claims the name.
bool injectCompetitor = false;

int failures = 0;

std::string Read(const fs::path &path) {
  std::ifstream in(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(in), {}};
}
void Check(bool ok, const char *label) {
  std::cout << (ok ? "PASS " : "FAIL ") << label << '\n';
  failures += !ok;
}
bool HasBackupDir(const fs::path &dir) {
  for (const auto &entry : fs::directory_iterator(dir))
    if (entry.is_directory() &&
        entry.path().filename().string().rfind("Listi backup-", 0) == 0)
      return true;
  return false;
}
std::string DigestFile(const std::string &path) {
  Sha256 sha;
  std::ifstream f(path, std::ios::binary);
  char buf[4096];
  while (f.read(buf, sizeof(buf)) || f.gcount() > 0)
    sha.Update(buf, static_cast<size_t>(f.gcount()));
  return sha.Finish();
}
Job MakeJob(const std::string &src, const std::string &dstDir,
            const struct stat &srcStat, const struct stat &dstParent) {
  Job job;
  job.action = Action::Copy;
  job.sources = {src};
  job.destination = dstDir;
  job.checkDestinationWindow = []{};
  job.expectedSources[src] = {int32_t(srcStat.st_dev), int64_t(srcStat.st_ino)};
  job.expectedDestination = {int32_t(dstParent.st_dev), int64_t(dstParent.st_ino)};
  return job;
}
} // namespace

extern "C" int __real_openat(int, const char *, int, ...);
extern "C" int __wrap_openat(int dir, const char *leaf, int flags, ...) {
  va_list ap;
  va_start(ap, flags);
  const auto mode = (flags & O_CREAT) ? va_arg(ap, int) : 0;
  va_end(ap);
  // Detect exclusive creation of the final destination leaf.
  // The staging leaf starts with ".listi-copy-" so it will never match.
  if ((flags & O_CREAT) && (flags & O_EXCL) && !watchedLeaf.empty() &&
      watchedLeaf == std::string(leaf)) {
    struct stat opened{};
    if (!fstat(dir, &opened) && opened.st_dev == watchedDir.st_dev &&
        opened.st_ino == watchedDir.st_ino) {
      ++exclusiveCreations;
      if (injectCompetitor) {
        injectCompetitor = false;
        const int other = __real_openat(dir, leaf, O_WRONLY | O_CREAT | O_EXCL, 0600);
        if (other >= 0) {
          if (write(other, "competitor", 10) != 10)
            ++failures;
          close(other);
        }
      }
    }
  }
  if (flags & O_CREAT)
    return __real_openat(dir, leaf, flags, mode);
  return __real_openat(dir, leaf, flags);
}

int main() {
  char scratch[] = "/tmp/listi-bfs-replace-XXXXXX";
  if (!mkdtemp(scratch)) {
    std::cerr << "Cannot create scratch directory\n";
    return 1;
  }
  const auto root = fs::canonical(scratch);
  const auto srcDir = root / "source";
  const auto dstDir = root / "destination";
  fs::create_directories(srcDir);
  fs::create_directory(dstDir);

  const std::string srcPayload("replace staging source payload\n");
  const std::string dstPayload("replace staging destination payload\n");

  // --- Case 1: ordinary replacement claims the name exclusively ---
  {
    const auto srcPath = srcDir / "file.txt";
    const auto dstPath = dstDir / "file.txt";
    std::ofstream(srcPath) << srcPayload;
    std::ofstream(dstPath) << dstPayload;

    struct stat srcStat{}, dstStat{}, dstParentStat{};
    lstat(srcPath.string().c_str(), &srcStat);
    lstat(dstPath.string().c_str(), &dstStat);
    stat(dstDir.string().c_str(), &dstParentStat);

    const std::string srcDigest = DigestFile(srcPath.string());
    const std::string dstDigest = DigestFile(dstPath.string());

    watchedLeaf = "file.txt";
    watchedDir = dstParentStat;
    exclusiveCreations = 0;

    const auto job = MakeJob(srcPath.string(), dstDir.string(), srcStat, dstParentStat);
    ComparedReplacement repl{dstStat, srcDigest, dstDigest};
    const auto r = RunComparedReplacement(job, {}, srcStat, repl);

    Check(r.completed == 1 && r.errors.empty(),
          "replace: copy completed without error");
    Check(fs::exists(dstPath) && Read(dstPath) == srcPayload,
          "replace: destination has source content");
    Check(exclusiveCreations == 1,
          "replace: final file created exclusively");
    Check(HasBackupDir(dstDir),
          "replace: backup directory exists in destination parent");

    // Cleanup for next case
    for (const auto &entry : fs::directory_iterator(dstDir))
      fs::remove_all(entry.path());
    watchedLeaf.clear();
  }

  // --- Case 2: strict replacement uses the same exclusive publication ---
  {
    const auto srcPath = srcDir / "file.txt";
    const auto dstPath = dstDir / "file.txt";
    std::ofstream(srcPath) << srcPayload;
    std::ofstream(dstPath) << dstPayload;

    struct stat srcStat{}, dstStat{}, dstParentStat{};
    lstat(srcPath.string().c_str(), &srcStat);
    lstat(dstPath.string().c_str(), &dstStat);
    stat(dstDir.string().c_str(), &dstParentStat);

    const std::string srcDigest = DigestFile(srcPath.string());
    const std::string dstDigest = DigestFile(dstPath.string());

    watchedLeaf = "file.txt";
    watchedDir = dstParentStat;
    exclusiveCreations = 0;

    const auto job = MakeJob(srcPath.string(), dstDir.string(), srcStat, dstParentStat);
    Hooks strict;
    strict.strictCopy = true;
    ComparedReplacement repl{dstStat, srcDigest, dstDigest};
    const auto r = RunComparedReplacement(job, strict, srcStat, repl);

    Check(r.completed == 1 && r.errors.empty(),
          "strictCopy replace: copy completed without error");
    Check(fs::exists(dstPath) && Read(dstPath) == srcPayload,
          "strictCopy replace: destination has source content");
    Check(exclusiveCreations == 1,
          "strictCopy replace: final file created exclusively");
    Check(HasBackupDir(dstDir),
          "strictCopy replace: backup directory exists in destination parent");

    // Cleanup
    for (const auto &entry : fs::directory_iterator(dstDir))
      fs::remove_all(entry.path());
    watchedLeaf.clear();
  }

  // --- Case 3: a file that takes the freed name first is left untouched ---
  {
    const auto srcPath = srcDir / "file.txt";
    const auto dstPath = dstDir / "file.txt";
    std::ofstream(srcPath) << srcPayload;
    std::ofstream(dstPath) << dstPayload;

    struct stat srcStat{}, dstStat{}, dstParentStat{};
    lstat(srcPath.string().c_str(), &srcStat);
    lstat(dstPath.string().c_str(), &dstStat);
    stat(dstDir.string().c_str(), &dstParentStat);

    const std::string srcDigest = DigestFile(srcPath.string());
    const std::string dstDigest = DigestFile(dstPath.string());

    watchedLeaf = "file.txt";
    watchedDir = dstParentStat;
    exclusiveCreations = 0;
    injectCompetitor = true;

    const auto job = MakeJob(srcPath.string(), dstDir.string(), srcStat, dstParentStat);
    ComparedReplacement repl{dstStat, srcDigest, dstDigest};
    const auto r = RunComparedReplacement(job, {}, srcStat, repl);
    watchedLeaf.clear();

    Check(!injectCompetitor && !r.completed && !r.errors.empty(),
          "race: replacement reports failure");
    Check(Read(dstPath) == "competitor",
          "race: concurrent file is not overwritten");
    Check(Read(srcPath) == srcPayload, "race: source is unchanged");
    bool originalKept = false;
    for (const auto &entry : fs::recursive_directory_iterator(dstDir))
      if (entry.is_regular_file() && entry.path() != dstPath &&
          Read(entry.path()) == dstPayload)
        originalKept = true;
    Check(originalKept, "race: replaced original is still recoverable");
  }

  fs::remove_all(root);
  return failures;
}
