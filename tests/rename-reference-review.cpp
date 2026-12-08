// SPDX-License-Identifier: MIT
#include "RenameReferences.h"
#include <Application.h>
#include <cassert>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <unistd.h>
using namespace Listi;
namespace fs = std::filesystem;

int main() {
  BApplication app("application/x-vnd.Kambuzi-RenameReferenceTest");
  char pattern[] = "/boot/home/listi-reference-check-XXXXXX";
  assert(mkdtemp(pattern));
  const fs::path root(pattern);
  fs::create_directory(root / "sub");
  auto a = (root / "A.wav").string(), b = (root / "B.wav").string();
  std::ofstream(a) << "aaa";
  std::ofstream(b) << "bbb";
  std::ofstream(root / "sub" / "guide.md")
      << "Listen to [track](../A.wav).\n"
      << "````\n```\n[not a link](../A.wav)\n````\n"
      << "[track]: ../B.wav#intro\n";
  std::ofstream(root / "sub" / "set.m3u8") << "../A.wav\nA.wav\nhttps://remote/A.wav\n";
  assert(symlink("guide.md", (root / "sub" / "alias.md").c_str()) == 0);
  BulkRenameOptions options;
  options.prefix = "new-";
  const auto plan = PreviewBulkRename(FreezeBulkRename(root.string(), {a,b}), options);
  assert(plan.HasValidChanges());
  const auto report = ReviewRenameReferences(plan, [] { return true; });
  assert(report.find("Matching lines: 3; documents read: 2.") != std::string::npos);
  assert(report.find("sub/guide.md:6  B.wav -> new-B.wav") != std::string::npos);
  assert(report.find("sub/guide.md:4") == std::string::npos);
  assert(report.find("alias.md") == std::string::npos);
  const MoveReferenceSelection moving{root.string(), a, plan.job.expectedDestination,
                                      plan.job.expectedSources.at(a)};
  const auto moveReport = ReviewMoveReferences(moving, [] { return true; });
  assert(moveReport.find("Matching lines: 2; documents read: 2.") != std::string::npos);
  assert(moveReport.find("sub/guide.md:1  A.wav") != std::string::npos);
  assert(moveReport.find("sub/set.m3u8:1  A.wav") != std::string::npos);
  bool swapped = false, rejectedDuringRead = false;
  try {
    ReviewMoveReferences(moving, [&] {
      if (!swapped) {
        fs::rename(a, root / "parked.wav");
        std::ofstream(a) << "zzz";
        swapped = true;
      }
      return true;
    });
  } catch (const std::runtime_error &) { rejectedDuringRead = true; }
  assert(swapped && rejectedDuringRead && fs::file_size(a) == fs::file_size(root / "parked.wav"));
  bool refused = false;
  try { ReviewRenameReferences(plan, [] { return true; }); }
  catch (const std::runtime_error &e) { refused = std::string(e.what()).find(a) != std::string::npos; }
  assert(refused && !fs::exists(root / "new-A.wav"));
  fs::remove_all(root);
  std::cout << "Rename and move references, fence length, symlink exclusion and equal-size replacement during review OK\n";
}
