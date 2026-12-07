// SPDX-License-Identifier: MIT
#include "OfflineCatalog.h"
#include "FileSearch.h"
#include "MessageStore.h"
#include "NameFilter.h"
#include "StoredFields.h"
#include "ShelfIdentity.h"
#include "UnavailableVolume.h"
#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <limits.h>
#include <set>
#include <string_view>
#include <stdexcept>
#include <sys/stat.h>

namespace Listi {
namespace {
constexpr uint32 kFormat = 'ofc1';
constexpr int32 kNameLimit = 5000;
constexpr size_t kNameBytes = 512 * 1024;

bool ValidRelative(const std::string &name) {
  if (name.empty() || name.front() == '/' || name.back() == '/') return false;
  const std::filesystem::path path(name);
  return path.lexically_normal() == path && *path.begin() != ".." && name != ".";
}
}

bool CatalogSource::MatchesSource(const CatalogSource &current) const {
  // Old catalogs and non-BFS volumes have no proof across a mount-ID change.
  const bool sameVolume = volumeKey.empty() ? device == current.device : volumeKey == current.volumeKey;
  return sameVolume && root == current.root && node == current.node &&
         created == current.created && nanos == current.nanos;
}

static CatalogSource IdentifySource(const std::string &root, const struct stat &info) {
  return {root, int64(info.st_dev), int64(info.st_ino), int64(info.st_crtim.tv_sec), int32(info.st_crtim.tv_nsec),
          BfsVolumeIdentity(info.st_dev)};
}

bool CatalogSource::SourcePresent() const {
  struct stat info;
  return !root.empty() && !InterruptedVolumes().ContainsDevice(device) &&
         !InterruptedVolumes().ContainsResolved(root) && !lstat(root.c_str(), &info) &&
         S_ISDIR(info.st_mode) && !InterruptedVolumes().ContainsDevice(info.st_dev) &&
         MatchesSource(IdentifySource(root, info));
}

OfflineCatalog OfflineCatalog::Capture(const std::string &folder, const std::function<bool()> &proceed,
                                       const CatalogSource *expected) {
  if (expected && !expected->SourcePresent())
    throw std::runtime_error("Offline: saved source unavailable or replaced. Catalog not changed.");
  char canonical[PATH_MAX];
  struct stat info;
  if (folder.empty() || folder.front() != '/' || InterruptedVolumes().ContainsResolved(folder) ||
      !realpath(folder.c_str(), canonical) || lstat(canonical, &info) || !S_ISDIR(info.st_mode) ||
      InterruptedVolumes().ContainsDevice(info.st_dev))
    throw std::runtime_error("Choose an available local folder.");
  OfflineCatalog snapshot;
  static_cast<CatalogSource &>(snapshot) = IdentifySource(canonical, info);
  if (expected && !expected->MatchesSource(snapshot))
    throw std::runtime_error("Offline: saved source does not match. Catalog not changed.");
  const auto prefix = snapshot.root == "/" ? snapshot.root : snapshot.root + "/";
  SearchRequest request;
  request.root = snapshot.root;
  request.flat = true;
  request.resultLimit = kNameLimit;
  size_t bytes = 0;
  const auto summary = SearchFiles(request, proceed, [&](const SearchHit &hit) {
    if (hit.path.compare(0, prefix.size(), prefix) != 0)
      throw std::runtime_error("Source folder changed during capture.");
    auto name = hit.path.substr(prefix.size());
    bytes += name.size();
    if (bytes > kNameBytes)
      throw std::runtime_error("Catalog name storage limit reached.");
    snapshot.names.push_back(std::move(name));
    return true;
  });
  if (!summary.error.empty()) throw std::runtime_error(summary.error);
  if (summary.limited || summary.skipped || summary.cancelled || !proceed() || !snapshot.SourcePresent())
    throw std::runtime_error("Folder scan incomplete; catalog not saved.");
  std::sort(snapshot.names.begin(), snapshot.names.end());
  return snapshot;
}

void OfflineCatalog::Save(const std::string &file) const {
  BMessage m(kFormat);
  CheckStoredField(m.AddString("root", root.c_str()));
  CheckStoredField(m.AddInt64("device", device));
  CheckStoredField(m.AddInt64("node", node));
  CheckStoredField(m.AddInt64("created", created));
  CheckStoredField(m.AddInt32("nanos", nanos));
  CheckStoredField(m.AddString("volume_key", volumeKey.c_str()));
  CheckStoredField(m.AddInt32("count", names.size()));
  for (const auto &name : names) CheckStoredField(m.AddString("name", name.c_str()));
  SaveMessageStore(file, m);
}

OfflineCatalog OfflineCatalog::Read(const std::string &file) {
  const auto m = LoadMessageStore(file, true);
  OfflineCatalog snapshot;
  if (m.what == 'none') return snapshot;
  snapshot.volumeKey = m.GetString("volume_key", "");
  snapshot.root = m.GetString("root", "");
  const int32 count = m.GetInt32("count", -1);
  type_code type;
  int32 actual = 0;
  const auto nameInfo = m.GetInfo("name", &type, &actual);
  if (m.what != kFormat || snapshot.root.empty() || snapshot.root.front() != '/' ||
      m.FindInt64("device", &snapshot.device) != B_OK || m.FindInt64("node", &snapshot.node) != B_OK ||
      m.FindInt64("created", &snapshot.created) != B_OK || m.FindInt32("nanos", &snapshot.nanos) != B_OK ||
      count < 0 || count > kNameLimit || (count == 0 ? nameInfo != B_NAME_NOT_FOUND :
      (nameInfo != B_OK || type != B_STRING_TYPE || actual != count)))
    throw std::runtime_error("Invalid offline catalog.");
  for (int32 i = 0; i < count; ++i) {
    const char *name;
    if (m.FindString("name", i, &name) != B_OK || !ValidRelative(name))
      throw std::runtime_error("Invalid offline catalog path.");
    snapshot.names.emplace_back(name);
  }
  return snapshot;
}

std::vector<std::string> OfflineCatalog::PairedNames(const std::string &first,
                                                     const std::string &second) const {
  const auto leafName = [](const std::string &s) {
    return !s.empty() && s != "." && s != ".." && s.find('/') == s.npos;
  };
  if (!leafName(first) || !leafName(second) || first == second)
    throw std::invalid_argument("Enter two distinct exact names, without folder paths.");

  std::set<std::string_view> companionFolders;
  for (std::string_view path : names) {
    const auto leaf = path.rfind('/') + 1;
    if (path.substr(leaf) == second)
      companionFolders.insert(path.substr(0, leaf));
  }
  std::vector<std::string> found;
  const auto prefix = root == "/" ? root : root + "/";
  for (const auto &name : names) {
    std::string_view path(name);
    const auto leaf = path.rfind('/') + 1;
    if (path.substr(leaf) == first && companionFolders.count(path.substr(0, leaf)))
      found.push_back(prefix + name);
  }
  return found;
}

std::vector<std::string> OfflineCatalog::Matches(const std::string &needle) const {
  const auto folded = FoldName(needle);
  const std::string prefix = root == "/" ? root : root + "/";
  std::vector<std::string> found;
  for (const auto &name : names) {
    const auto leaf = name.substr(name.rfind('/') + 1);
    if (FoldName(leaf).find(folded) != std::string::npos) found.push_back(prefix + name);
  }
  return found;
}
}
