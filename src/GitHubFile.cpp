// SPDX-License-Identifier: MIT
#include "GitHubFile.h"
#include "GitHubSnapshot.h"
#include "PluginLoader.h"
#include <exception>
#include <algorithm>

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
  const auto *plugin = NetPlugin();
  if (!plugin) throw std::runtime_error("Install listi_net to browse GitHub repositories.");
  std::string json;
  GetGitHubObject(folder, "trees/" + id, false, [&](const char *p, size_t n) {
    if (n > 16 * 1024 * 1024 - json.size())
      throw std::runtime_error("GitHub directory listing exceeds 16 MiB.");
    json.append(p, n);
  }, control);
  struct Call {
    const Location &folder;
    const TransferControl &control;
    std::vector<FileEntry> files;
    std::exception_ptr failure;
  } call{folder, control, {}, {}};
  const ListiGitHubHostV1 host{
      &call,
      [](void *context) -> int {
        auto &call = *static_cast<Call *>(context);
        try { call.control.Check(); return 1; }
        catch (...) { call.failure = std::current_exception(); return 0; }
      },
      [](void *context, const ListiGitHubRowV1 *row) -> int {
        auto &call = *static_cast<Call *>(context);
        try {
          FileEntry file;
          file.name = row->name;
          file.providerIdentity = row->id;
          file.path = ChildLocation(call.folder.URL(), file.name);
          file.size = row->size;
          file.permissions = row->permissions;
          file.directory = row->directory;
          file.link = row->link;
          file.sizeKnown = row->sizeKnown;
          file.permissionsKnown = row->permissionsKnown;
          call.files.push_back(std::move(file));
          return 1;
        } catch (...) { call.failure = std::current_exception(); return 0; }
      }};
  char tree[41] = {}, error[1024] = {};
  const auto status = plugin->githubTree(json.data(), json.size(), id.c_str(), &host,
                                         tree, sizeof(tree), error, sizeof(error));
  if (call.failure) std::rethrow_exception(call.failure);
  if (status != kListiOk) throw std::runtime_error(*error ? error : "GitHub directory parsing failed.");
  resolved = tree;
  return std::move(call.files);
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
