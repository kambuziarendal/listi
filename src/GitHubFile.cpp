// SPDX-License-Identifier: MIT
#include "GitHubFile.h"
#include "GitHubSnapshot.h"
#include <Json.h>
#include <JsonMessageWriter.h>
#include <algorithm>
#include <cmath>
#include <set>

namespace Listi {
namespace {
bool ObjectId(const std::string &id) {
  return id.size() == 40 && id.find_first_not_of("0123456789abcdef") == std::string::npos;
}
[[noreturn]] void InvalidTree() {
  throw std::runtime_error("GitHub returned an invalid or incomplete directory listing.");
}
std::vector<FileEntry> ReadTree(const Location &folder, const std::string &id,
                                const TransferControl &control, std::string &resolved) {
  std::string json;
  GetGitHubObject(folder, "trees/" + id, false, [&](const char *p, size_t n) {
    if (n > 16 * 1024 * 1024 - json.size())
      throw std::runtime_error("GitHub directory listing exceeds 16 MiB.");
    json.append(p, n);
  }, control);
  BMessage result, entries;
  bool truncated;
  if (BJson::Parse(json.data(), json.size(), result) != B_OK ||
      result.FindBool("truncated", &truncated) != B_OK ||
      result.FindMessage("tree", &entries) != B_OK || entries.what != B_JSON_MESSAGE_WHAT_ARRAY)
    InvalidTree();
  if (truncated)
    throw std::runtime_error("GitHub truncated this directory listing; reload a smaller folder.");
  const std::string treeId = result.GetString("sha", "");
  if (!ObjectId(treeId) || (id != "HEAD" && treeId != id))
    InvalidTree();
  std::set<std::string> names;
  std::vector<FileEntry> files;
  const int32 count = entries.CountNames(B_ANY_TYPE);
  for (int32 i = 0; i < count; ++i) {
    control.Check();
    BMessage row;
    if (entries.FindMessage(std::to_string(i).c_str(), &row) != B_OK)
      InvalidTree();
    FileEntry file;
    file.name = row.GetString("path", "");
    file.providerIdentity = row.GetString("sha", "");
    if (!ObjectId(file.providerIdentity) || !names.insert(file.name).second ||
        file.name.find_first_of("\r\n") != std::string::npos)
      InvalidTree();
    file.path = ChildLocation(folder.URL(), file.name);
    const std::string mode = row.GetString("mode", ""), type = row.GetString("type", "");
    if (type == "tree" && mode == "040000") {
      file.directory = true;
      file.permissions = 0755;
      file.sizeKnown = false;
    } else if (type == "blob" && (mode == "100644" || mode == "100755")) {
      const double bytes = row.GetDouble("size", -1);
      if (!(bytes >= 0 && bytes <= 9007199254740991.0 && std::floor(bytes) == bytes))
        InvalidTree();
      file.size = static_cast<int64_t>(bytes);
      file.permissions = mode == "100755" ? 0755 : 0644;
    } else if ((type == "blob" && mode == "120000") || (type == "commit" && mode == "160000")) {
      file.link = true; // Never follow Git symlinks or submodules.
      file.sizeKnown = file.permissionsKnown = false;
    } else
      InvalidTree();
    files.push_back(std::move(file));
  }
  resolved = treeId;
  return files;
}
std::vector<FileEntry> Tree(const Location &folder, const std::string &id,
                            const TransferControl &control, std::string *resolved = nullptr) {
  const auto epoch = gitHubEpoch.load();
  const auto purge = GitHubObservations::privatePurge.load();
  try {
    std::string tree;
    auto files = ReadTree(folder, id, control, tree);
    if (epoch != gitHubEpoch.load() || purge != GitHubObservations::privatePurge.load()) throw Cancelled();
    if (id == "HEAD") {
      auto seen = GitHubObservations::SawHead(folder.repository, epoch, purge, tree);
      if (!seen.revision) throw Cancelled();
      if (control.gitSnapshot && !control.gitSnapshot->revision)
        *control.gitSnapshot = std::move(seen);
    }
    if (resolved) *resolved = std::move(tree);
    return files;
  } catch (const Cancelled &) {
    throw;
  } catch (const std::exception &) {
    GitHubObservations::Failed(folder.repository, epoch);
    throw;
  }
}
}
std::vector<FileEntry> ListGitHub(const Location &location, const TransferControl &control) {
  const auto suffix = GitHubRowSuffix();
  Location folder = location;
  folder.path = "/";
  auto entries = Tree(folder, "HEAD", control);
  size_t start = 1;
  while (start < location.path.size()) {
    const auto end = location.path.find('/', start);
    const auto name = location.path.substr(start, end - start);
    auto child = std::find_if(entries.begin(), entries.end(), [&](const auto &entry) {
      return entry.name == name && entry.directory;
    });
    if (child == entries.end())
      throw std::runtime_error("Folder does not exist on the GitHub default branch: " + name);
    folder = ParseLocation(child->path);
    entries = Tree(folder, child->providerIdentity, control);
    if (end == std::string::npos)
      break;
    start = end + 1;
  }
  if (suffix != GitHubRowSuffix())
    throw std::runtime_error("GitHub account changed. Reload this folder.");
  for (auto &entry : entries) entry.providerIdentity += suffix;
  return entries;
}
// A comparison walks children from one observed Git tree, not a series of
// independently resolved HEADs. The caller rechecks its selected root last.
std::vector<FileEntry> ListGitHubTree(const FileEntry &directory, const TransferControl &control) {
  CheckGitHubRow(directory.providerIdentity);
  const auto id = directory.providerIdentity.substr(0, 40);
  if (!directory.directory || directory.link || !ObjectId(id))
    InvalidTree();
  auto entries = Tree(ParseLocation(directory.path), id, control);
  CheckGitHubRow(directory.providerIdentity);
  for (auto &entry : entries) entry.providerIdentity += directory.providerIdentity.substr(40);
  return entries;
}
bool StatGitHub(const Location &location, FileEntry &entry, const TransferControl &control) {
  if (location.path == "/") {
    const auto suffix = GitHubRowSuffix();
    std::string tree;
    Tree(location, "HEAD", control, &tree); // An inaccessible repository is not an empty root.
    CheckGitHubRow(tree + suffix);
    entry = {};
    entry.path = location.URL();
    entry.directory = true;
    entry.providerIdentity = tree + suffix;
    return true;
  }
  const auto url = location.URL();
  for (auto &item : ListGitHub(ParseLocation(ParentLocation(url)), control)) {
    if (item.path == url) {
      entry = std::move(item);
      return true;
    }
  }
  return false;
}
void ReadGitHub(const Location &location, const DataSink &sink, const TransferControl &control) {
  FileEntry resolved;
  const FileEntry *entry = control.gitBlob;
  if (!entry) {
    if (!StatGitHub(location, resolved, control))
      throw std::runtime_error("GitHub file no longer exists.");
    entry = &resolved;
  }
  CheckGitHubRow(entry->providerIdentity);
  const auto blob = entry->providerIdentity.substr(0, 40);
  if (entry->path != location.URL() || entry->directory || entry->link ||
      !entry->sizeKnown || entry->size < 0 || !ObjectId(blob))
    throw std::runtime_error("Select an ordinary GitHub file.");
  int64_t remaining = entry->size;
  GetGitHubObject(location, "blobs/" + blob, true, [&](const char *p, size_t n) {
    if (n > static_cast<uint64_t>(remaining))
      throw std::runtime_error("GitHub blob length does not match the repository entry.");
    sink(p, n);
    remaining -= n;
    control.Tick(n);
  }, control);
  if (remaining != 0)
    throw std::runtime_error("Incomplete GitHub blob download.");
}
}
