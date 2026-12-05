// SPDX-License-Identifier: MIT
#include "DuplicateReview.h"
#include "DuplicateAttributes.h"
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
};
}

DuplicateReview ReviewDuplicates(const std::vector<std::string> &folders, const TransferControl &control,
                                 DuplicateMode mode) {
  Scan scan(control, mode);
  Descriptor root(open("/", O_DIRECTORY | O_RDONLY | O_CLOEXEC));
  if (root.fd < 0) SystemError("Open filesystem root");
  for (const auto &chosen : folders) {
    control.Check();
    if (chosen.empty() || chosen.front() != '/') {
      scan.Skip(chosen + ": choose a local folder.");
      continue;
    }
    std::string path;
    try {
      Available(chosen);
      path = Canonical(chosen);
    } catch (const std::exception &e) { scan.Skip(e.what()); continue; }
    struct stat folder;
    fs_info info;
    if (lstat(path.c_str(), &folder) || !S_ISDIR(folder.st_mode) ||
        fs_stat_dev(folder.st_dev, &info) || (info.flags & B_FS_IS_SHARED)) {
      scan.Skip(chosen + ": local folder unavailable.");
      continue;
    }
    scan.List(AT_FDCWD, path.c_str(), path, folder.st_dev, 0);
  }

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
}
