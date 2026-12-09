// SPDX-License-Identifier: MIT
// Verify that compare-and-replace operations use rename (CommitUnusedName)
// rather than double-writing bytes via PublishNewFile, when backup+capture has
// freed the destination name. The staging file must be renamed into place, not
// copied into a freshly exclusive-created file.
// With strictCopy=true the double-write path must be used instead.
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
// Count how many times the watched leaf was opened O_CREAT|O_EXCL.
// Rename path:       0  (staging is renamed into place, never created fresh)
// Double-write path: 1  (staging bytes copied to a new exclusive file)
int exclusiveCreations = 0;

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
      watchedLeaf == std::string(leaf))
    ++exclusiveCreations;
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

  // --- Case 1: replaceEligible uses rename path (no exclusive creation) ---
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
    exclusiveCreations = 0;

    const auto job = MakeJob(srcPath.string(), dstDir.string(), srcStat, dstParentStat);
    ComparedReplacement repl{dstStat, srcDigest, dstDigest};
    const auto r = RunComparedReplacement(job, {}, srcStat, repl);

    Check(r.completed == 1 && r.errors.empty(),
          "replace: copy completed without error");
    Check(fs::exists(dstPath) && Read(dstPath) == srcPayload,
          "replace: destination has source content");
    Check(exclusiveCreations == 0,
          "replace: staging renamed into place, no exclusive creation of final file");
    Check(HasBackupDir(dstDir),
          "replace: backup directory exists in destination parent");

    // Cleanup for next case
    for (const auto &entry : fs::directory_iterator(dstDir))
      fs::remove_all(entry.path());
    watchedLeaf.clear();
  }

  // --- Case 2: strictCopy=true forces double-write through PublishNewFile ---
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
          "strictCopy replace: PublishNewFile created final file exclusively (double-write)");
    Check(HasBackupDir(dstDir),
          "strictCopy replace: backup directory exists in destination parent");

    // Cleanup
    for (const auto &entry : fs::directory_iterator(dstDir))
      fs::remove_all(entry.path());
    watchedLeaf.clear();
  }

  fs::remove_all(root);
  return failures;
}
