// SPDX-License-Identifier: MIT
// A new file on the same BFS volume is published by creating the final name
// exclusively, so a file that appears there concurrently is never overwritten.
// A rename cannot promise this on Haiku.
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
// Exclusive creations of the final destination leaf.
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
  char scratch[] = "/tmp/listi-bfs-newcopy-XXXXXX";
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

  {
    watchedLeaf = "file.txt";
    exclusiveCreations = 0;
    const auto r = Run({Action::Copy, {(srcDir / "file.txt").string()}, dstDir.string()}, {});
    const auto dst = dstDir / "file.txt";
    Check(r.completed == 1 && r.errors.empty(), "new copy completed without error");
    Check(fs::exists(dst) && Read(dst) == payload, "new copy has the source content");
    Check(exclusiveCreations == 1, "new copy creates the final file exclusively");
    Check(!HasStagingFile(dstDir), "new copy leaves no staging file");
    fs::remove(dst);
    watchedLeaf.clear();
  }

  fs::remove_all(root);
  return failures;
}
