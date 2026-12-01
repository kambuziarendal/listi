// SPDX-License-Identifier: MIT
#include "BulkRename.h"
#include "JobSnapshot.h"
#include <Application.h>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fcntl.h>
#include <fstream>
#include <iterator>
#include <limits>
#include <stdexcept>
#include <sys/stat.h>
#include <unistd.h>

using namespace Listi;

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
      files.emplace(entry.path().filename().string(), Read(entry.path().string()));
    return files;
  };
  const auto original = snapshot();
  const auto batch = FreezeBulkRename(folder, sources);
  for (size_t a = 0; a < names.size(); ++a) {
    for (size_t b = 0; b < names.size(); ++b) {
      for (size_t c = 0; c < names.size(); ++c) {
        BulkRenameOptions options;
        options.overrides = {{sources[0], names[a]}, {sources[1], names[b]},
                             {sources[2], names[c]}};
        const auto preview = PreviewBulkRename(batch, options);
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
        if (result.completed || result.cancelled ||
            result.errors != std::vector<std::string>{kBulkRenamePreviewOnly} ||
            result.bulkRenameUndo || result.bulkRenameRecoveryNeeded ||
            result.outcomes.size() != sources.size())
          fail();
        const std::array<size_t, 3> targets{a, b, c};
        for (size_t i = 0; i < sources.size(); ++i) {
          const auto &outcome = result.outcomes[i];
          if (outcome.source != sources[i] ||
              outcome.destination != Join(folder, names[targets[i]]) ||
              outcome.status != "unprocessed" ||
              outcome.detail != kBulkRenamePreviewOnly)
            fail();
        }
        if (snapshot() != original)
          fail();
      }
    }
  }
  for (const auto &source : sources)
    unlink(source.c_str());
  unlink(occupied.c_str());
  rmdir(folder.c_str());
  Check(true, "216 mappings (including free, occupied and duplicate targets) "
              "retain all names and bytes; every row reports unprocessed");
}
} // namespace

int main() {
  BApplication app("application/x-vnd.Kambuzi-BulkRenameTests");
  char temp[] = "/boot/home/listi-bulk-tests-XXXXXX";
  if (!mkdtemp(temp))
    return 2;
  const std::string root(temp), folder = root + "/entries";
  try {
    CheckPlaceholder(root);
    CheckMappings(root + "/mappings");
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
    Check(preview.HasValidChanges() && preview.rows[0].after == "Pre æ folder.v1 end 04" &&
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
    dates.overrides[b] = "{mtime}-manual";
    dates.overrides[c] = ".link";
    dated = PreviewBulkRename(batch, dates);
    Check(dated.HasValidChanges() && dated.rows[0].after == "{mtime}-manual",
          "per-row overrides are exact names, even with a date token");

    BulkRenameOptions wideNumber;
    wideNumber.number = true;
    wideNumber.start = std::numeric_limits<unsigned>::max();
    const auto wide = PreviewBulkRename(batch, wideNumber);
    const auto next = uint64_t(wideNumber.start) + 1;
    Check(wide.HasValidChanges() &&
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
    auto queued = DecodeJob(EncodeJob(preview.job, 'brrt'));
    for (auto action : {Action::BulkRename, Action::UndoBulkRename}) {
      queued.action = action;
      const auto result = Run(queued, {});
      Check(result.completed == 0 && !result.bulkRenameUndo &&
                !result.bulkRenameRecoveryNeeded &&
                result.errors == std::vector<std::string>{kBulkRenamePreviewOnly} &&
                result.outcomes.size() == queued.sources.size(),
            "previously queued apply and undo report the beta restriction");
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
