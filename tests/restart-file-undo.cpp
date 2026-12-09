// SPDX-License-Identifier: MIT
// Native BFS test: save and restore a local file rename/move undo across
// RestartRename instances. Each case uses a fresh undo file and verifies
// identity-based acceptance or rejection.
//
// Requires a writable directory on the boot BFS volume; run only on Haiku.

#include "ArchiveJobChecks.h"
#include "BulkRenameInternal.h"
#include "DirectoryFinalization.h"
#include "FileOperation.h"
#include "LocalFileHistory.h"
#include "PreviewPinBudget.h"
#include "RestartRename.h"
#include "VirtualFile.h"
#include <fs_info.h>
#include <iostream>
#include <fcntl.h>
#include <fstream>
#include <filesystem>
#include <string>
#include <sys/stat.h>
#include <unistd.h>

namespace fs = std::filesystem;
using namespace Listi;
using BulkRenameInternal::Stamp;

namespace {
int failures = 0;
void Check(bool ok, const char *label) {
  std::cout << (ok ? "PASS " : "FAIL ") << label << '\n';
  failures += !ok;
}

// Build a LocalHistoryRow and step representing a completed rename.
// currentPath: where the file is now (undo source, row.source)
// originalPath: where it was before (undo destination, row.target)
// fileStat: stat of the file at currentPath
// pins->from is the parent of currentPath; pins->to is the parent of originalPath.
std::shared_ptr<LocalHistoryStep> BuildStep(const std::string &currentPath,
                                             const std::string &originalPath,
                                             const struct stat &fileStat) {
  struct stat fromSt{}, toSt{};
  const auto fromDir = ParentLocation(currentPath);
  const auto toDir = ParentLocation(originalPath);
  if (lstat(fromDir.c_str(), &fromSt) || lstat(toDir.c_str(), &toSt))
    throw std::runtime_error("Cannot stat parent directories");

  auto pins = std::make_shared<LocalHistoryPins>();
  pins->budget = std::make_shared<PreviewPinBudget>();
  pins->from = std::make_shared<PinnedDirectory>(
      fromDir, fromSt.st_dev, fromSt.st_ino, true);
  if (fromDir == toDir)
    pins->to = pins->from;
  else
    pins->to = std::make_shared<PinnedDirectory>(
        toDir, toSt.st_dev, toSt.st_ino, true);

  pins->file = std::make_shared<ArchiveJobChecks::FD>(
      openat(pins->from->Descriptor(), Leaf(currentPath).c_str(),
             O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC));
  if (pins->file->n < 0)
    throw std::runtime_error("Cannot open test file");

  NodeIdentity srcId{int32_t(fileStat.st_dev), int64_t(fileStat.st_ino)};
  NodeIdentity srcParent{int32_t(fromSt.st_dev), int64_t(fromSt.st_ino)};
  NodeIdentity tgtParent{int32_t(toSt.st_dev), int64_t(toSt.st_ino)};

  LocalHistoryRow row{currentPath, originalPath, Stamp(fileStat),
                      srcId, srcParent, tgtParent,
                      {"", Stamp(fileStat)}, std::move(pins)};

  auto step = std::make_shared<LocalHistoryStep>();
  step->rows.push_back(std::move(row));
  return step;
}

Job MakeJob(Action action, const std::string &currentPath,
            const std::string &originalPath, const struct stat &fileStat) {
  Job job;
  job.action = action;
  job.localHistory = BuildStep(currentPath, originalPath, fileStat);
  job.sources.push_back(currentPath);
  return job;
}
} // namespace

int main() {
  char tempdir[] = "/tmp/Listi-restart-file-XXXXXX";
  if (!mkdtemp(tempdir)) {
    std::cerr << "Cannot create temp directory\n";
    return 1;
  }
  const auto root = fs::canonical(tempdir);

  // Verify the temp directory is on the boot BFS volume as required.
  {
    fs_info vol{};
    struct stat st{};
    if (lstat(root.c_str(), &st) || fs_stat_dev(st.st_dev, &vol) ||
        strcmp(vol.fsh_name, "bfs") || (vol.flags & (B_FS_IS_REMOVABLE | B_FS_IS_SHARED)) ||
        st.st_dev != dev_for_path("/boot")) {
      std::cout << "SKIP Not a boot BFS fixture directory; test requires Haiku.\n";
      fs::remove_all(root);
      return 0;
    }
  }

  // Case 1: Save and reload a Rename undo — file unchanged, target vacant.
  {
    const auto file = (root / "renamed.txt").string();
    const auto original = (root / "original.txt").string();
    std::ofstream(file) << "case1 content";
    struct stat st{};
    Check(!lstat(file.c_str(), &st), "case1 stat");

    const auto undoPath = (root / "undo-case1").string();
    {
      RestartRename writer;
      writer.Take(undoPath);
      writer.Save(MakeJob(Action::Rename, file, original, st));
    }
    {
      RestartRename reader;
      const auto loaded = reader.Take(undoPath);
      Check(loaded.has_value(), "case1 loaded");
      if (loaded) {
        Check(loaded->action == Action::Rename, "case1 action");
        Check(loaded->localHistory != nullptr, "case1 has localHistory");
        if (loaded->localHistory && !loaded->localHistory->rows.empty()) {
          const auto &row = loaded->localHistory->rows[0];
          Check(loaded->localHistory->rows.size() == 1, "case1 row count");
          Check(row.source == file, "case1 source path");
          Check(row.target == original, "case1 target path");
          Check(row.pins != nullptr, "case1 pins present");
          Check(row.pins && row.pins->file && row.pins->file->n >= 0, "case1 fd valid");
          Check(row.pins && row.pins->from != nullptr, "case1 from pin");
          Check(row.pins && row.pins->to != nullptr, "case1 to pin");
        }
      }
    }
    fs::remove(file);
  }

  // Case 2: Changed file rejected — stamp mismatch after content modification.
  {
    const auto file = (root / "changed.txt").string();
    const auto original = (root / "changed-original.txt").string();
    std::ofstream(file) << "original content";
    struct stat st{};
    Check(!lstat(file.c_str(), &st), "case2 stat");

    const auto undoPath = (root / "undo-case2").string();
    {
      RestartRename writer;
      writer.Take(undoPath);
      writer.Save(MakeJob(Action::Rename, file, original, st));
    }

    // Advance past the BFS timestamp quantum, then modify the file.
    usleep(500000);
    std::ofstream(file) << "modified content";

    {
      RestartRename reader;
      const auto loaded = reader.Take(undoPath);
      Check(!loaded.has_value(), "case2 changed file rejected");
    }
    fs::remove(file);
  }

  // Case 3: Deleted file rejected.
  {
    const auto file = (root / "deleted.txt").string();
    const auto original = (root / "deleted-original.txt").string();
    std::ofstream(file) << "will be deleted";
    struct stat st{};
    Check(!lstat(file.c_str(), &st), "case3 stat");

    const auto undoPath = (root / "undo-case3").string();
    {
      RestartRename writer;
      writer.Take(undoPath);
      writer.Save(MakeJob(Action::Rename, file, original, st));
    }
    fs::remove(file);

    {
      RestartRename reader;
      const auto loaded = reader.Take(undoPath);
      Check(!loaded.has_value(), "case3 deleted file rejected");
    }
  }

  // Case 4: Occupied destination rejected.
  {
    const auto file = (root / "occupant-src.txt").string();
    const auto original = (root / "occupant-dst.txt").string();
    std::ofstream(file) << "occupant source";
    struct stat st{};
    Check(!lstat(file.c_str(), &st), "case4 stat");

    const auto undoPath = (root / "undo-case4").string();
    {
      RestartRename writer;
      writer.Take(undoPath);
      writer.Save(MakeJob(Action::Rename, file, original, st));
    }

    // Create a file at the target location — undo destination is occupied.
    std::ofstream(original) << "occupant at destination";

    {
      RestartRename reader;
      const auto loaded = reader.Take(undoPath);
      Check(!loaded.has_value(), "case4 occupied destination rejected");
    }
    fs::remove(file);
    fs::remove(original);
  }

  // Case 5: Corrupt record rejected.
  {
    const auto file = (root / "corrupt-src.txt").string();
    const auto original = (root / "corrupt-dst.txt").string();
    std::ofstream(file) << "content for corruption test";
    struct stat st{};
    Check(!lstat(file.c_str(), &st), "case5 stat");

    const auto undoPath = (root / "undo-case5").string();
    {
      RestartRename writer;
      writer.Take(undoPath);
      writer.Save(MakeJob(Action::Rename, file, original, st));
    }

    // Corrupt the undo file.
    {
      std::ofstream corrupt(undoPath, std::ios::binary | std::ios::app);
      corrupt << "corruption bytes";
    }

    {
      RestartRename reader;
      const auto loaded = reader.Take(undoPath);
      Check(!loaded.has_value(), "case5 corrupt record rejected");
    }
    fs::remove(file);
  }

  // Case 6: Move action saved and reloaded correctly.
  {
    const auto file = (root / "moved.txt").string();
    const auto original = (root / "moved-original.txt").string();
    std::ofstream(file) << "move case content";
    struct stat st{};
    Check(!lstat(file.c_str(), &st), "case6 stat");

    const auto undoPath = (root / "undo-case6").string();
    {
      RestartRename writer;
      writer.Take(undoPath);
      writer.Save(MakeJob(Action::Move, file, original, st));
    }
    {
      RestartRename reader;
      const auto loaded = reader.Take(undoPath);
      Check(loaded.has_value(), "case6 move loaded");
      Check(loaded && loaded->action == Action::Move, "case6 action is Move");
    }
    fs::remove(file);
  }

  // Case 7: Second Take() on same instance returns empty (lock already held).
  {
    const auto undoPath = (root / "undo-case7").string();
    RestartRename r;
    r.Take(undoPath);
    const auto second = r.Take(undoPath);
    Check(!second.has_value(), "case7 second Take returns empty");
  }

  fs::remove_all(root);

  if (failures == 0)
    std::cout << "All restart-file-undo cases passed.\n";
  return failures ? 1 : 0;
}
