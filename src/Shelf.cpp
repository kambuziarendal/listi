// SPDX-License-Identifier: MIT
#include "TransferCommand.h"
#include "Shelf.h"
#include "ArchiveJobs.h"
#include "ShelfIdentity.h"
#include "UnavailableVolume.h"
#include <algorithm>
#include <cstdlib>
#include <iterator>
#include <limits.h>
#include <stdexcept>
#include <sys/stat.h>

namespace Listi {
namespace {
NodeIdentity Identity(const struct stat &st) {
  return {int32_t(st.st_dev), int64_t(st.st_ino)};
}

bool Matches(const NodeIdentity &identity, const struct stat &st) {
  return identity.device == int32_t(st.st_dev) &&
         identity.inode == int64_t(st.st_ino);
}

std::string Parent(const std::string &path) {
  return path.substr(0, std::max<size_t>(1, path.find_last_of('/')));
}

std::string Resolve(const std::string &directory) {
  char path[PATH_MAX];
  if (directory.empty() || directory.front() != '/' ||
      !realpath(directory.c_str(), path))
    throw std::runtime_error("Folder is unavailable: " + directory);
  return path;
}

ShelfEntry Capture(const std::string &path) {
  auto leaf = Leaf(path);
  if (path.empty() || path.front() != '/' || leaf.empty() || leaf == "." ||
      leaf == "..")
    throw std::runtime_error("The Shelf accepts ordinary local entries only.");

  // Resolve parent aliases, but never follow the selected entry if it is a
  // symbolic link. Distinct hard-link names are also distinct references.
  auto parent = Resolve(Parent(path));
  auto source = Join(parent, leaf);
  struct stat st;
  if (lstat(source.c_str(), &st) ||
      !(S_ISREG(st.st_mode) || S_ISDIR(st.st_mode) || S_ISLNK(st.st_mode)))
    throw std::runtime_error("Entry is unavailable or unsupported: " + source);
  if (S_ISDIR(st.st_mode)) {
    struct stat parentStat;
    if (stat(parent.c_str(), &parentStat) || st.st_dev != parentStat.st_dev)
      throw std::runtime_error("The Shelf cannot collect volume roots.");
  }
  return {source, Identity(st), S_ISDIR(st.st_mode),
          CaptureShelfProof(source, st)};
}
bool SameObject(const ShelfEntry &a, const ShelfEntry &b) {
  if (a.proof && b.proof) {
    const auto &x = *a.proof, &y = *b.proof;
    return x.device == y.device && x.volumeRoot == y.volumeRoot &&
           x.entry == y.entry && x.kind == y.kind;
  }
  return !a.proof && !b.proof && !a.restored && !b.restored &&
         a.path == b.path && a.identity.device == b.identity.device &&
         a.identity.inode == b.identity.inode;
}
} // namespace

bool ShelfEntry::VerifiedRegularFile(struct stat &info) const {
  return !unresolved && proof && !InterruptedVolumes().ContainsDevice(identity.device) &&
         !InterruptedVolumes().ContainsResolved(path) && !lstat(path.c_str(), &info) &&
         S_ISREG(info.st_mode) && Matches(identity, info) &&
         CheckShelfProof(*proof, info) == ShelfState::Ready;
}

ShelfState ShelfEntry::State() const {
  if (restored && unresolved)
    return restoredState;
  struct stat st;
  if (lstat(path.c_str(), &st))
    return ShelfState::Missing;
  if (restored || proof) {
    if (!proof)
      return ShelfState::Ambiguous;
    auto state = CheckShelfProof(*proof, st);
    if (state != ShelfState::Ready)
      return state;
    if (unresolved || !Matches(identity, st))
      return ShelfState::Ambiguous;
  }
  return Matches(identity, st) ? ShelfState::Ready : ShelfState::Replaced;
}

size_t Shelf::Add(const std::vector<std::string> &paths,
                  const std::map<std::string, NodeIdentity> &expected) {
  if (paths.empty() || paths.size() > kMaximumEntries)
    throw std::runtime_error("Select between 1 and 1024 local entries first.");

  std::vector<ShelfEntry> additions;
  for (const auto &path : paths) {
    auto entry = Capture(path);
    if (!expected.empty()) {
      auto original = expected.find(path);
      if (original == expected.end() ||
          entry.identity.device != original->second.device ||
          entry.identity.inode != original->second.inode)
        throw std::runtime_error("An entry changed after it was selected.");
    }
    additions.push_back(std::move(entry));
  }
  std::lock_guard<std::mutex> lock(mutex);
  std::map<std::string, const ShelfEntry *> existing;
  for (const auto &entry : current.entries)
    existing.emplace(entry.path, &entry);
  std::vector<ShelfEntry> unique;
  for (const auto &entry : additions) {
    const auto [found, inserted] = existing.emplace(entry.path, &entry);
    if (inserted) {
      unique.push_back(entry);
    } else if (found->second->unresolved || !SameObject(*found->second, entry)) {
      throw std::runtime_error("The Shelf already has a different or unresolved reference at " +
          entry.path + ". Nothing added. Open the Shelf and choose Relink or remove the old reference.");
    }
  }
  if (current.entries.size() + unique.size() > kMaximumEntries)
    throw std::runtime_error("The Shelf can hold up to 1024 entries.");
  if (!unique.empty()) {
    current.entries.insert(current.entries.end(), unique.begin(),
                           unique.end());
    ++current.revision;
  }
  return unique.size();
}

std::set<std::string> ShelfSnapshot::RetainSelection(
    const ShelfSnapshot &previous, const std::set<std::string> &paths) const {
  if (paths.empty() || revision == previous.revision)
    return paths;
  return MatchShelfSelection(previous.entries, paths, entries);
}

std::set<std::string> MatchShelfSelection(const std::vector<ShelfEntry> &previous,
    const std::set<std::string> &paths, const std::vector<ShelfEntry> &entries) {
  std::set<std::string> retained;
  for (const auto &old : previous) {
    if (!paths.count(old.path))
      continue;
    const auto matches = [&](const ShelfEntry &item) {
      return SameObject(old, item);
    };
    auto found = std::find_if(entries.begin(), entries.end(), matches);
    if (found != entries.end() &&
        std::none_of(std::next(found), entries.end(), matches) &&
        std::count_if(previous.begin(), previous.end(), matches) == 1)
      retained.insert(found->path);
  }
  return retained;
}

void Shelf::Remove(const std::set<std::string> &paths,
                   std::optional<size_t> expectedRevision) {
  std::lock_guard<std::mutex> lock(mutex);
  if (expectedRevision && current.revision != *expectedRevision)
    throw std::runtime_error("The Shelf changed. Select the references again.");
  auto &entries = current.entries;
  auto end = std::remove_if(entries.begin(), entries.end(),
                            [&](const auto &e) { return paths.count(e.path); });
  if (end != entries.end()) {
    entries.erase(end, entries.end());
    ++current.revision;
  }
}

void Shelf::Reorder(const std::vector<std::string> &paths, size_t expectedRevision) {
  std::lock_guard<std::mutex> lock(mutex);
  if (current.revision != expectedRevision)
    throw std::runtime_error("The Shelf changed. Choose the reference again.");
  if (paths.size() != current.entries.size())
    throw std::runtime_error("The new order must include every reference.");
  std::map<std::string, const ShelfEntry *> remaining;
  for (const auto &entry : current.entries)
    remaining.emplace(entry.path, &entry);
  std::vector<ShelfEntry> ordered;
  ordered.reserve(paths.size());
  for (const auto &path : paths) {
    auto found = remaining.find(path);
    if (found == remaining.end())
      throw std::runtime_error("The new order includes a duplicate or unknown reference.");
    ordered.push_back(*found->second);
    remaining.erase(found);
  }
  current.entries.swap(ordered);
  ++current.revision;
}

void Shelf::Clear() {
  std::lock_guard<std::mutex> lock(mutex);
  if (!current.entries.empty()) {
    current.entries.clear();
    ++current.revision;
  }
}

void Shelf::Load(std::vector<ShelfEntry> entries, size_t revision) {
  ResolveShelfReferences(entries);
  std::lock_guard<std::mutex> lock(mutex);
  if (current.revision != revision)
    throw std::runtime_error("The Shelf changed. Load the collection again.");
  current.entries = std::move(entries);
  ++current.revision;
}

bool Shelf::RefreshSavedReferences() {
  auto next = Snapshot();
  ResolveShelfReferences(next.entries);
  std::lock_guard<std::mutex> lock(mutex);
  if (current.revision != next.revision)
    return false;
  for (size_t i = 0; i < next.entries.size(); ++i) {
    auto &old = current.entries[i];
    auto &updated = next.entries[i];
    if (old.path != updated.path || old.unresolved != updated.unresolved ||
        old.restoredState != updated.restoredState ||
        old.identity.device != updated.identity.device ||
        (old.proof && updated.proof &&
         !(old.proof->parent == updated.proof->parent))) {
      current.entries = std::move(next.entries);
      ++current.revision;
      break;
    }
  }
  return true;
}

void Shelf::Relink(const std::string &oldPath, const std::string &newPath,
                   size_t revision, const std::optional<NodeIdentity> &expected,
                   const std::optional<ShelfNodeStamp> &stamp) {
  auto replacement = Capture(newPath);
  if ((expected && (expected->device != replacement.identity.device ||
                    expected->inode != replacement.identity.inode)) ||
      (stamp && replacement.proof && !(replacement.proof->entry == *stamp)))
    throw std::runtime_error("The chosen entry changed. Open the chooser again.");
  std::lock_guard<std::mutex> lock(mutex);
  if (current.revision != revision)
    throw std::runtime_error("The Shelf changed. Choose the reference again.");
  auto &entries = current.entries;
  auto selected = std::find_if(entries.begin(), entries.end(),
                               [&](const auto &entry) {
                                 return entry.path == oldPath;
                               });
  if (selected == entries.end())
    throw std::runtime_error("That reference is no longer on the Shelf.");
  if (selected->State() == ShelfState::Ready)
    throw std::runtime_error("That reference is already available.");
  if (std::any_of(entries.begin(), entries.end(), [&](const auto &entry) {
        return entry.path != oldPath && entry.path == replacement.path;
      }))
    throw std::runtime_error("That entry is already on the Shelf.");
  *selected = std::move(replacement);
  ++current.revision;
}

ShelfSnapshot Shelf::Snapshot() const {
  std::lock_guard<std::mutex> lock(mutex);
  return current;
}

std::vector<SelectionDocument> ShelfSnapshot::SelectedDocuments(const std::set<std::string> &paths) const {
  if (paths.empty())
    throw std::runtime_error("Select regular files in the collection first.");
  std::vector<SelectionDocument> documents;
  for (const auto &entry : entries) {
    if (!paths.count(entry.path)) continue;
    struct stat info;
    if (!entry.VerifiedRegularFile(info))
      throw std::runtime_error("Not a verified local regular file: " + entry.path);
    documents.push_back({entry.path, entry.identity.device, entry.identity.inode,
                         info.st_size, info.st_mtime});
  }
  if (documents.size() != paths.size())
    throw std::runtime_error("The collection selection changed. Reopen the collection.");
  return documents;
}

void CheckShelfSources(const ShelfSnapshot &shelf, Action action) {
  if (shelf.entries.empty())
    throw std::runtime_error("Add entries to the Shelf first.");
  std::set<std::string> names;
  for (const auto &entry : shelf.entries) {
    if (entry.State() != ShelfState::Ready)
      throw std::runtime_error("Relink or remove the missing or replaced reference (including ambiguous identity): " +
                               entry.path);
    const auto name = Leaf(entry.path);
    if (!names.insert(name).second)
      throw std::runtime_error(
          "Two Shelf entries have the same name: " + name +
          ". Remove one reference and try again.");
  }
  if (action != Action::Move)
    return;
  std::set<std::string> paths;
  for (const auto &entry : shelf.entries)
    paths.insert(entry.path);
  for (const auto &entry : shelf.entries) {
    const auto prefix = entry.path + "/";
    const auto child = paths.lower_bound(prefix);
    if (entry.directory && child != paths.end() && child->rfind(prefix, 0) == 0)
      throw std::runtime_error(
          "Remove either a folder or its contents from the Shelf before moving.");
  }
}

Job PrepareShelfTransfer(const ShelfSnapshot &shelf, Action action,
                         const std::string &folder) {
  CheckShelfSources(shelf, action);
  Job job;
  job.action = action;
  job.destination = job.destinationFolder = Resolve(folder);
  struct stat st;
  if (stat(job.destination.c_str(), &st) || !S_ISDIR(st.st_mode))
    throw std::runtime_error("Choose an available local destination folder.");
  job.expectedDestination = Identity(st);
  for (const auto &entry : shelf.entries) {
    job.sources.push_back(entry.path);
    job.expectedSources.emplace(entry.path, entry.identity);
  }
  return PrepareTransfer(std::move(job));
}

Job PrepareShelfArchive(const ShelfSnapshot &shelf) {
  CheckShelfSources(shelf, Action::CreateArchive);
  std::vector<std::string> paths;
  for (const auto &entry : shelf.entries)
    paths.push_back(entry.path);
  auto job = PrepareArchiveJob(false, paths);
  for (const auto &entry : shelf.entries) {
    const auto &captured = job.expectedSources.at(entry.path);
    if (captured.device != entry.identity.device ||
        captured.inode != entry.identity.inode)
      throw std::runtime_error("Relink or remove the missing or replaced reference (including ambiguous identity): " +
                               entry.path);
  }
  return job;
}
} // namespace Listi
