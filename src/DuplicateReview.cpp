// SPDX-License-Identifier: MIT
#include "DuplicateReview.h"
#include "DuplicateAttributes.h"
#include "CrossFolderDuplicates.h"
#include "DisplayPathBytes.h"
#include "ExclusiveFileOutput.h"
#include "NamedEntry.h"
#include "DuplicateSidecars.h"
#include <optional>
#include "ChecksumManifest.h"
#include "ManifestFiles.h"
#include <dirent.h>
#include <algorithm>
#include <cstring>
#include <memory>
#include <fs_info.h>
#include <map>
#include <set>

namespace Listi {
using namespace ManifestFiles;
namespace {
struct Scan {
  const TransferControl &control;
  DuplicateReview result;
  DuplicateSidecars sidecars;
  std::set<std::string> directories;
  std::map<off_t, std::vector<DuplicateFile>> sizes;
  std::map<std::string, std::vector<DuplicateFile>> names;
  size_t entries = 0;
  std::map<std::string, struct stat> *folderWitnesses = nullptr;

  Scan(const TransferControl &c, DuplicateMode mode) : control(c) { result.mode = mode; }

  void Skip(const std::string &detail) {
    if (!result.skipped++) result.firstIssue = detail;
  }

  void List(int parent, const char *leaf, const std::string &path, dev_t device, size_t depth) {
    control.Check();
    if (directories.count(path)) return;
    if (depth > 128) { Skip(path + ": folder nesting limit."); return; }
    Descriptor fd(openat(parent, leaf, O_DIRECTORY | O_RDONLY | O_NOFOLLOW | O_CLOEXEC));
    if (fd.fd < 0) { Skip(path + ": " + strerror(errno)); return; }
    struct stat opened;
    if (fstat(fd.fd, &opened) || opened.st_dev != device) {
      Skip(path + ": folder unavailable or on another volume.");
      return;
    }
    std::unique_ptr<DIR, decltype(&closedir)> dir(fdopendir(fd.fd), closedir);
    if (!dir) { Skip(path + ": " + strerror(errno)); return; }
    fd.fd = -1; // fdopendir owns the descriptor.
    directories.insert(path);
    if (folderWitnesses) folderWitnesses->emplace(path, opened);
    const int current = dirfd(dir.get());
    bool complete = true;
    for (;;) {
      control.Check();
      errno = 0;
      auto *entry = readdir(dir.get());
      if (!entry) {
        if (errno) Skip(path + ": " + strerror(errno));
        else if (complete && result.mode == DuplicateMode::Contents) sidecars.CompleteFolder(path, opened);
        break;
      }
      std::string name(entry->d_name);
      if (name == "." || name == "..") continue;
      Require(++entries <= 50000, "Scan exceeds 50,000 entries. Choose smaller folders.");
      auto child = path + (path == "/" ? "" : "/") + name;
      struct stat st;
      if (fstatat(current, name.c_str(), &st, AT_SYMLINK_NOFOLLOW)) {
        Skip(child + ": " + strerror(errno));
        complete = false;
        continue;
      }
      if (result.mode == DuplicateMode::Contents) sidecars.Observe(child, name, st);
      if (st.st_dev != device) {
        Skip(child + ": mounted volume not traversed.");
      } else if (S_ISDIR(st.st_mode)) {
        List(current, name.c_str(), child, device, depth + 1);
      } else if (S_ISREG(st.st_mode)) {
        auto &bucket = result.mode == DuplicateMode::ExactName ? names[name] : sizes[st.st_size];
        bucket.push_back({std::move(child), st, {}, {}});
      }
    }
  }
  void ListRoot(const std::string &chosen) {
    control.Check();
    if (chosen.empty() || chosen.front() != '/') {
      Skip(chosen + ": choose a local folder.");
      return;
    }
    std::string path;
    try {
      Available(chosen);
      path = Canonical(chosen);
    } catch (const std::exception &e) { Skip(e.what()); return; }
    struct stat folder;
    fs_info info;
    if (lstat(path.c_str(), &folder) || !S_ISDIR(folder.st_mode) ||
        fs_stat_dev(folder.st_dev, &info) || (info.flags & B_FS_IS_SHARED)) {
      Skip(chosen + ": local folder unavailable.");
      return;
    }
    List(AT_FDCWD, path.c_str(), path, folder.st_dev, 0);
  }
};
}

DuplicateReview ReviewDuplicates(const std::vector<std::string> &folders, const TransferControl &control,
                                 DuplicateMode mode) {
  Scan scan(control, mode);
  Descriptor root(open("/", O_DIRECTORY | O_RDONLY | O_CLOEXEC));
  if (root.fd < 0) SystemError("Open filesystem root");
  for (const auto &chosen : folders) scan.ListRoot(chosen);

  // Exact names (including the extension) use the filesystem's original
  // bytes. No size prefilter, case folding, normalization or content read.
  for (auto &[name, files] : scan.names) {
    control.Check();
    if (files.size() > 1) scan.result.groups.push_back(std::move(files));
  }

  for (auto &[size, files] : scan.sizes) {
    control.Check();
    if (files.size() < 2) continue;
    if (mode == DuplicateMode::Size) {
      scan.result.groups.push_back(std::move(files));
      continue;
    }
    std::map<std::string, std::vector<DuplicateFile>> hashes;
    for (auto &file : files) {
      control.Check();
      try {
        auto digest = VerifiedFileSha256(root.fd, "/", file.path.substr(1), file.revision, control);
        hashes[digest].push_back(std::move(file));
      } catch (const Cancelled &) { throw; }
      catch (const std::exception &e) { scan.Skip(file.path + ": " + e.what()); }
    }
    for (auto &[hash, group] : hashes)
      if (group.size() > 1) scan.result.groups.push_back(std::move(group));
  }
  // CheckNamed opens the regular file read-only through pinned, no-follow
  // descriptors and compares its currently opened revision with the listing.
  // It does not read payload bytes: name and size matches are not content matches.
  for (auto &group : scan.result.groups) {
    std::sort(group.begin(), group.end(), [](const auto &a, const auto &b) { return a.path < b.path; });
    std::optional<DuplicateAttributes> reference;
    std::vector<DuplicateFile> verified;
    for (auto &file : group) {
      control.Check();
      std::optional<DuplicateAttributes> attrs;
      if (mode == DuplicateMode::Contents) {
        try { attrs = ReadDuplicateAttributes(root.fd, file, control); }
        catch (const Cancelled &) { throw; }
        catch (const std::exception &e) { file.attributeComparison = std::string("not verified: ") + e.what(); }
      }
      try {
        CheckNamed(root.fd, "/", file.path.substr(1), file.revision);
      } catch (const std::exception &e) {
        scan.Skip(file.path + ": " + e.what());
        continue;
      }
      if (attrs) {
        if (reference) file.attributeComparison = CompareDuplicateAttributes(*reference, *attrs);
        else {
          file.attributeComparison = "reference (" + std::to_string(attrs->size()) + " attributes)";
          reference = std::move(attrs);
        }
      }
      verified.push_back(std::move(file));
    }
    if (mode == DuplicateMode::Contents && verified.size() > 1) scan.sidecars.Compare(root.fd, verified, control);
    group = std::move(verified);
  }
  auto &groups = scan.result.groups;
  groups.erase(std::remove_if(groups.begin(), groups.end(), [](const auto &g) { return g.size() < 2; }), groups.end());
  return std::move(scan.result);
}

std::string ReviewArchiveCoverage(const std::vector<std::string> &folders, const TransferControl &control,
                                  std::string *fullReport) {
  for (const auto &folder : folders) Available(folder);
  const auto roots = DistinctReviewRoots(folders);
  Descriptor root(open("/", O_RDONLY | O_DIRECTORY | O_CLOEXEC));
  if (root.fd < 0) SystemError("Open filesystem root");
  struct Inventory {
    struct Observation {
      std::string path, digest;
      struct stat revision;
    };
    std::vector<Observation> files;
    std::map<std::string, struct stat> directories;
    size_t skipped = 0;
    std::string firstIssue;
    bool treeChanged = false;
  };
  Inventory sides[2];
  for (int side = 0; side < 2; ++side) {
    auto &inventory = sides[side];
    Scan scan(control, DuplicateMode::Size);
    scan.folderWitnesses = &inventory.directories;
    scan.ListRoot(roots[side]);
    for (const auto &bucket : scan.sizes) {
      for (const auto &file : bucket.second) {
        control.Check();
        std::string digest;
        try {
          digest = VerifiedFileSha256(root.fd, "/", file.path.substr(1), file.revision, control);
        } catch (const Cancelled &) { throw; }
        catch (const std::exception &e) { scan.Skip(file.path + ": " + e.what()); }
        inventory.files.push_back({file.path, std::move(digest), file.revision});
      }
    }
    inventory.skipped = scan.result.skipped;
    inventory.firstIssue = std::move(scan.result.firstIssue);
  }
  for (auto &side : sides) {
    for (auto &file : side.files) {
      control.Check();
      if (file.digest.empty()) continue;
      try {
        CheckNamed(root.fd, "/", file.path.substr(1), file.revision);
      } catch (const std::exception &e) {
        file.digest.clear();
        if (!side.skipped++) side.firstIssue = file.path + ": " + e.what();
      }
    }
    for (const auto &folder : side.directories) {
      control.Check();
      struct stat now;
      Available(folder.first);
      if (lstat(folder.first.c_str(), &now) || !SameRevision(folder.second, now)) {
        side.treeChanged = true;
        if (!side.skipped++) side.firstIssue = folder.first + ": directory changed.";
      }
    }
  }
  const auto &source = sides[0], &archive = sides[1];
  std::set<std::string> digests;
  for (const auto &file : archive.files)
    if (!file.digest.empty()) digests.insert(file.digest);

  struct Counts {
    size_t matched = 0, missing = 0, unknown = 0;
    std::string Describe() const {
      return std::to_string(matched) + " matched, " + std::to_string(missing) +
          " without a content match, " + std::to_string(unknown) + " unknown.";
    }
  };
  std::map<std::string, Counts> byFolder;
  const auto prefix = FolderPrefix(roots[0]);
  size_t exceptions = 0;
  std::string rows, allRows;
  for (const auto &file : source.files) {
    control.Check();
    const auto slash = file.path.find('/', prefix.size());
    // Empty key: files directly in the source root, not its entire subtree.
    auto &counts = byFolder[slash == std::string::npos ? "" :
        file.path.substr(prefix.size(), slash - prefix.size())];
    const char *label;
    const bool matched = !source.treeChanged && !archive.treeChanged && !file.digest.empty() && digests.count(file.digest);
    if (matched) {
      ++counts.matched;
      label = "Matched: ";
    } else if (source.treeChanged || file.digest.empty() || archive.skipped) {
      ++counts.unknown;
      label = "Unknown: ";
    } else {
      ++counts.missing;
      label = "No content match: ";
    }
    if (fullReport) allRows += "\n" + std::string(label) + DisplayPathBytes(file.path, PathByteDisplay::QuotedLiteral);
    if (!matched && ++exceptions <= 2000) rows += "\n" + std::string(label) + DisplayPathBytes(file.path);
  }
  Counts total;
  std::string foldersText;
  constexpr size_t folderLimit = 100;
  size_t displayed = 0;
  for (const auto &[folder, counts] : byFolder) {
    control.Check();
    total.matched += counts.matched;
    total.missing += counts.missing;
    total.unknown += counts.unknown;
    if (displayed < folderLimit) {
      ++displayed;
      foldersText += "\n  " + (folder.empty() ? std::string("./") : DisplayPathBytes(folder) + "/") +
          ": " + counts.Describe();
    }
  }
  std::string text = "Source: " + DisplayPathBytes(roots[0]) + "\nArchive: " + DisplayPathBytes(roots[1]) +
      "\nObserved regular files (SHA-256): " + total.Describe();
  if (source.skipped) text += "\nIncomplete source: " + DisplayPathBytes(source.firstIssue);
  if (archive.skipped) text += "\nIncomplete archive: " + DisplayPathBytes(archive.firstIssue);
  if (!foldersText.empty()) {
    text += "\nBy source folder (observed files in each subtree; ./ = direct files only):" + foldersText;
    if (displayed < byFolder.size())
      text += "\nOnly the first " + std::to_string(displayed) + " of " +
          std::to_string(byFolder.size()) + " folder groups are shown.";
  }
  const std::string footer = "\nContents at scan time only; links are not followed. Not proof of an independent backup.";
  if (fullReport) *fullReport = text + allRows + footer + "\n";
  if (exceptions > 2000) text += "\nOnly the first 2,000 unmatched or unknown paths are shown.";
  return text + rows + "\nContents at scan time only; links are not followed. Not proof of an independent backup.";
}
void SaveArchiveCoverage(const std::string &folder, const std::string &leaf, const std::string &report) {
  if (folder.empty() || folder.front() != '/') throw std::runtime_error("Choose a local destination folder.");
  ValidateEntryLeaf(leaf);
  Destination output((folder == "/" ? "/" : folder + "/") + leaf);
  SaveExclusiveFile(output.directory.Descriptor(), leaf, 0600,
      [&](int fd) { WriteOutputBytes(fd, report.data(), report.size()); },
      [&] { output.directory.Verify(); });
}
}
