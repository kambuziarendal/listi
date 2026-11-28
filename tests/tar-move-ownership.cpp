// SPDX-License-Identifier: MIT
#include "ArchiveJobs.h"
#include "VirtualFile.h"
#include <Application.h>
#include <cstdio>
#include <fcntl.h>
#include <cstring>
#include <sys/stat.h>
#include <iostream>

namespace {
const char *changedArchive = nullptr;
bool substituted = false;
}
// At disposal of the previous archive, the new archive is durable and its
// receipt has been determined. Substitute another revision before move cleanup.
extern "C" int __real_unlinkat(int, const char *, int);
extern "C" int __wrap_unlinkat(int parent, const char *leaf, int flags) {
  const int status = __real_unlinkat(parent, leaf, flags);
  if (!status && changedArchive && !substituted && !flags && !strcmp(leaf, "target.tar")) {
    const auto target = Listi::Join(Listi::ParentLocation(changedArchive), leaf);
    substituted = !rename(changedArchive, target.c_str());
  }
  return status;
}

int main(int argc, char **argv) {
  using namespace Listi;
  BApplication app("application/x-vnd.Listi-tar-move-ownership");
  if (argc != 3 && argc != 4)
    return 2;
  const std::string input = argv[1];
  const bool local = Leaf(input) == "local-item" || Leaf(input) == "tree";
  struct stat destination;
  if (stat(argv[2], &destination))
    return 2;
  const bool expectRefusal = argc == 4 && !strcmp(argv[3], "unsupported");
  const bool directoryConflict = argc == 4 && !strcmp(argv[3], "directory-conflict");
  const bool extraTime = argc == 4 && !strcmp(argv[3], "extra-time");
  const bool timeMismatch = argc == 4 && !strcmp(argv[3], "time-mismatch");
  const bool cpio = Leaf(input) == "source.cpio";
  std::string target = argv[2];
  if (!S_ISDIR(destination.st_mode)) {
    target = OpenArchive(target);
    if (!cpio && Leaf(argv[2]) != "target.cpio")
      target = ChildLocation(target, "recv");
  }
  std::vector<std::string> sources{input};
  if (!local) {
    const auto source = OpenArchive(input);
    if (cpio)
      sources = {ChildLocation(source, "memo")};
    else
      sources = {ChildLocation(ChildLocation(source, "box"), "tree"), ChildLocation(source, "loose")};
  }
  if (argc == 4 && !expectRefusal && !directoryConflict && !timeMismatch && !extraTime)
    changedArchive = argv[3];
  auto result = Run(PrepareArchiveMove(Job{Action::Move, sources, target}), {});
  bool rejectedReplacement = false;
  for (const auto &error : result.errors) {
    std::cerr << error << std::endl;
    if (extraTime && error.find("Cannot preserve additional TAR timestamps") != std::string::npos)
      return result.completed == 0 && result.completedRoots.empty() ? 0 : 1;
    if (timeMismatch && error.find("Destination timestamp or ownership differs") != std::string::npos)
      return result.completed == 0 && result.completedRoots.empty() ? 0 : 1;
    if (directoryConflict && error.find("conflicting TAR metadata") != std::string::npos)
      return result.completed == 0 && result.completedRoots.empty() ? 0 : 1;
    if (expectRefusal && error.find("Cannot preserve selected permissions or ownership") != std::string::npos)
      return result.completed == 0 && result.completedRoots.empty() ? 0 : 1;
    rejectedReplacement |= error.find("Destination archive changed after publication") != std::string::npos;
  }
  if (expectRefusal || directoryConflict || timeMismatch || extraTime) return 1;
  if (local && Leaf(argv[2]) == "target.cpio" && !result.copyLimitations)
    return 1;
  if (changedArchive)
    return substituted && rejectedReplacement && result.completed == 0 && result.completedRoots.empty() ? 0 : 1;
  return result.completed == int(sources.size()) && result.errors.empty() ? 0 : 1;
}
