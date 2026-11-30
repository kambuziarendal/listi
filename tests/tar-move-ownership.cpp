// SPDX-License-Identifier: MIT
#include "ArchiveJobs.h"
#include "VirtualFile.h"
#include <Application.h>
#include <sys/stat.h>
#include <iostream>

int main(int argc, char **argv) {
  using namespace Listi;
  BApplication app("application/x-vnd.Listi-tar-move-ownership");
  if (argc != 3)
    return 2;
  const std::string input = argv[1];
  const auto source = Leaf(input) == "local-item" ? input : ChildLocation(OpenArchive(input), "memo");
  struct stat st;
  if (stat(argv[2], &st))
    return 2;
  const std::string target = S_ISDIR(st.st_mode) ? argv[2] : OpenArchive(argv[2]);
  const auto result = Run(PrepareArchiveMove(Job{Action::Move, {source}, target}), {});
  if (result.completed || !result.completedRoots.empty() || result.errors.size() != 1 ||
      result.errors.front().find("Use Copy") == std::string::npos)
    return 1;
  std::cout << "PASS archive Move refused before either ownership-bearing input changed" << std::endl;
  return 0;
}
