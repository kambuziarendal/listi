// SPDX-License-Identifier: MIT
// Verify that same-volume BFS copies use rename (CommitUnusedName) rather
// than double-writing bytes. The staging file must become the final destination
// directly, not be copied into a freshly exclusive-created file.
// With strictCopy=true the double-write path must be used instead.
#include "FileOperation.h"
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
bool HasStagingFile(const fs::path &dir) {
  for (const auto &entry : fs::directory_iterator(dir))
    if (entry.path().filename().string().rfind(".listi-copy-", 0) == 0)
      return true;
  return false;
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
  char scratch[] = "/tmp/listi-bfs-rename-XXXXXX";
  if (!mkdtemp(scratch)) {
    std::cerr << "Cannot create scratch directory\n";
    return 1;
  }
  const auto root = fs::canonical(scratch);
  const auto srcDir = root / "source";
  const auto dstDir = root / "destination";
  fs::create_directories(srcDir);
  fs::create_directory(dstDir);

  const std::string payload("rename staging test payload\n");
  std::ofstream(srcDir / "file.txt") << payload;

  // --- Case 1: same-volume BFS copy uses rename path ---
  {
    watchedLeaf = "file.txt";
    exclusiveCreations = 0;
    const auto r = Run({Action::Copy, {(srcDir / "file.txt").string()}, dstDir.string()}, {});
    const auto dst = dstDir / "file.txt";
    Check(r.completed == 1 && r.errors.empty(),
          "rename path: copy completed without error");
    Check(fs::exists(dst) && Read(dst) == payload,
          "rename path: destination has correct content");
    Check(exclusiveCreations == 0,
          "rename path: staging file renamed into place, no exclusive creation of final file");
    Check(!HasStagingFile(dstDir),
          "rename path: no staging file left in destination directory");
    fs::remove(dst);
    watchedLeaf.clear();
  }

  // --- Case 2: strictCopy=true forces double-write through PublishNewFile ---
  {
    watchedLeaf = "file.txt";
    exclusiveCreations = 0;
    Hooks strict;
    strict.strictCopy = true;
    const auto r = Run({Action::Copy, {(srcDir / "file.txt").string()}, dstDir.string()}, strict);
    const auto dst = dstDir / "file.txt";
    Check(r.completed == 1 && r.errors.empty(),
          "strictCopy path: copy completed without error");
    Check(fs::exists(dst) && Read(dst) == payload,
          "strictCopy path: destination has correct content");
    Check(exclusiveCreations == 1,
          "strictCopy path: PublishNewFile created final file exclusively (double-write)");
    Check(!HasStagingFile(dstDir),
          "strictCopy path: staging file removed after double-write");
    fs::remove(dst);
    watchedLeaf.clear();
  }

  fs::remove_all(root);
  return failures;
}
