// SPDX-License-Identifier: MIT
#include "FolderSize.h"

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <dirent.h>
#include <fcntl.h>
#include <limits>
#include <memory>
#include <map>
#include <set>
#include <unistd.h>
#include <vector>

namespace Listi {
static size_t AgeBand(timespec modified, timespec scanTime) {
  size_t band = 4;
  if (scanTime.tv_nsec >= 0 && modified.tv_nsec >= 0 && modified.tv_nsec < 1000000000 &&
      (modified.tv_sec != 0 || modified.tv_nsec != 0)) {
    // Compare completed seconds; borrow one if the fractional part is negative.
    const double seconds = std::difftime(scanTime.tv_sec, modified.tv_sec) -
                           (scanTime.tv_nsec < modified.tv_nsec ? 1 : 0);
    if (seconds < 0)
      band = 3;
    else if (seconds < 30 * 86400)
      band = 0;
    else if (seconds < 365 * 86400)
      band = 1;
    else
      band = 2;
  }
  return band;
}

void ModificationAges::Count(timespec modified, timespec scanTime, uint64_t bytes) {
  const size_t band = AgeBand(modified, scanTime);
  ++bands[band].files;
  bands[band].bytes += bytes;
}

namespace {
constexpr int kDirectoryFlags = O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC;
struct CloseDirectory {
  void operator()(DIR *dir) const { closedir(dir); }
};
constexpr size_t kMaxOmissionExamples = 12;
using Directory = std::unique_ptr<DIR, CloseDirectory>;

bool SameDirectory(const struct stat &a, const struct stat &b) {
  return S_ISDIR(a.st_mode) && S_ISDIR(b.st_mode) &&
         a.st_dev == b.st_dev && a.st_ino == b.st_ino;
}

bool SameTimes(const struct stat &a, const struct stat &b) {
  return a.st_mtim.tv_sec == b.st_mtim.tv_sec &&
         a.st_mtim.tv_nsec == b.st_mtim.tv_nsec &&
         a.st_ctim.tv_sec == b.st_ctim.tv_sec &&
         a.st_ctim.tv_nsec == b.st_ctim.tv_nsec;
}

struct Folder {
  std::string name;
  std::string path;
  struct stat identity {};
  Directory entries;

  int Descriptor() const { return dirfd(entries.get()); }
};

class Scan {
public:
  explicit Scan(const std::atomic_bool &stop) : stop(stop) {
    if (clock_gettime(CLOCK_REALTIME, &scanTime) != 0)
      scanTime.tv_nsec = -1;
  }

  FolderSizeResult Run(const std::string &path, const struct stat &expected) {
    if (path.empty() || path.front() != '/' || !S_ISDIR(expected.st_mode)) {
      Omit(path, "Not an absolute local folder");
      return std::move(result);
    }
    std::vector<Folder> stack;
    if (!Push(stack, "/", "/"))
      return std::move(result);
    for (size_t i = 1; i < path.size();) {
      const auto end = path.find('/', i);
      const auto component = path.substr(i, end == std::string::npos ? end : end - i);
      i = end == std::string::npos ? path.size() : end + 1;
      if (Cancelled())
        return std::move(result);
      if (component.empty() || component == ".")
        continue;
      if (component == "..") {
        Omit(path, "Cannot scan a path with unresolved parent components");
        return std::move(result);
      }
      if (!Push(stack, component, ChildPath(stack.back(), component)))
        return std::move(result);
    }
    if (!SameDirectory(expected, stack.back().identity)) {
      Omit(path, "The selected folder was replaced");
      return std::move(result);
    }
    const size_t rootDepth = stack.size();
    volume = expected.st_dev;
    directories.emplace(expected.st_dev, expected.st_ino);
    auto &entries = result.entries;
    while (!Cancelled()) {
      auto name = ReadName(stack.back());
      if (name.empty())
        break;
      entries.emplace_back(std::move(name));
    }
    // Visit each immediate entry in raw name order so cross-entry hard links
    // always credit the same entry, regardless of filesystem enumeration.
    std::sort(entries.begin(), entries.end(), [](const auto &a, const auto &b) {
      return a.name < b.name;
    });
    size_t processed = 0;
    for (; processed < entries.size() && !Cancelled(); ++processed) {
      current = &entries[processed];
      Visit(stack, current->name, true);
      while (stack.size() > rootDepth && !Cancelled()) {
        auto name = ReadName(stack.back());
        if (!name.empty()) {
          Visit(stack, name);
          continue;
        }
        Verify(stack, stack.size() - 1, true);
        stack.pop_back();
      }
      current->cancelled = stack.size() > rootDepth;
    }
    current = nullptr;
    entries.erase(entries.begin() + processed, entries.end());
    std::sort(entries.begin(), entries.end(), [](const auto &a, const auto &b) {
      return a.bytes != b.bytes ? a.bytes > b.bytes : a.name < b.name;
    });
    // The scan holds directory descriptors, not paths. Check that the
    // originally selected path still connects to those same directories.
    for (size_t i = 0; i < rootDepth; ++i)
      if (!Verify(stack, i, i + 1 == rootDepth)) {
        result.rootChanged = true;
        break;
      }
    Cancelled();
    return std::move(result);
  }

private:
  const std::atomic_bool &stop;
  timespec scanTime{};
  FolderSizeResult result;
  FolderSizeEntry *current = nullptr;
  dev_t volume = 0;
  std::set<std::pair<dev_t, ino_t>> directories;
  // entries does not grow during traversal. Track only the last subtree that
  // counted this inode; immediate entries are traversed one at a time.
  std::map<std::pair<dev_t, ino_t>, const FolderSizeEntry *> lastSubtree;

  bool Cancelled() {
    result.cancelled = stop.load(std::memory_order_relaxed);
    return result.cancelled;
  }

  void Add(uint64_t FolderSizeCounts::*count, uint64_t amount = 1) {
    result.*count += amount;
    if (current)
      current->*count += amount;
  }

  std::string ReadName(const Folder &folder) {
    while (true) {
      errno = 0;
      auto *entry = readdir(folder.entries.get());
      if (!entry) {
        if (errno)
          Omit(folder.path, strerror(errno));
        return {};
      }
      std::string name = entry->d_name;
      if (name != "." && name != "..")
        return name;
    }
  }

  void RecordOmission(const std::string &path, const char *reason) {
    auto &examples = result.omissions;
    if (std::any_of(examples.begin(), examples.end(), [&](const auto &example) {
          return example.path == path && example.reason == reason;
        }))
      return;
    if (examples.size() < kMaxOmissionExamples)
      examples.push_back({path, reason});
    else
      result.omissionsLimited = true;
  }

  void Omit(const std::string &path, const char *reason) {
    Add(&FolderSizeCounts::errors);
    RecordOmission(path, reason);
  }

  void SkipVolume(const std::string &path) {
    Add(&FolderSizeCounts::otherVolumes);
    RecordOmission(path, "Other device or mounted volume");
  }

  static std::string ChildPath(const Folder &parent, const std::string &name) {
    return parent.path == "/" ? "/" + name : parent.path + "/" + name;
  }

  bool Push(std::vector<Folder> &stack, const std::string &name, std::string path,
            const struct stat *expected = nullptr) {
    const int parent = stack.empty() ? AT_FDCWD : stack.back().Descriptor();
    const int fd = openat(parent, name.c_str(), kDirectoryFlags);
    if (fd < 0) {
      Omit(path, strerror(errno));
      return false;
    }
    struct stat opened {};
    if (fstat(fd, &opened)) {
      Omit(path, strerror(errno));
      close(fd);
      return false;
    }
    if (expected && opened.st_dev != volume) {
      SkipVolume(path);
      close(fd);
      return false;
    }
    if (expected && !SameDirectory(*expected, opened)) {
      Omit(path, "Folder changed before it could be read");
      close(fd);
      return false;
    }
    auto *raw = fdopendir(fd);
    if (!raw) {
      Omit(path, strerror(errno));
      close(fd);
      return false;
    }
    Folder folder{name, std::move(path), opened, Directory(raw)};
    stack.push_back(std::move(folder));
    return true;
  }

  bool Verify(const std::vector<Folder> &stack, size_t i, bool checkTimes = false) {
    const auto &folder = stack[i];
    const int parent = i == 0 ? AT_FDCWD : stack[i - 1].Descriptor();
    struct stat lookup {};
    if (fstatat(parent, folder.name.c_str(), &lookup, AT_SYMLINK_NOFOLLOW) ||
        !SameDirectory(folder.identity, lookup)) {
      Omit(folder.path, "Folder or its mount changed during the scan");
      return false;
    }
    if (checkTimes && !SameTimes(folder.identity, lookup)) {
      Omit(folder.path, "Folder entries changed during the scan");
      return false;
    }
    return true;
  }

  void Visit(std::vector<Folder> &stack, const std::string &name,
             bool immediate = false) {
    const auto &parent = stack.back();
    struct stat entry {};
    if (fstatat(parent.Descriptor(), name.c_str(), &entry, AT_SYMLINK_NOFOLLOW)) {
      Omit(ChildPath(parent, name), strerror(errno));
      return;
    }
    if (immediate) {
      current->directory = S_ISDIR(entry.st_mode);
      current->device = entry.st_dev;
      current->node = entry.st_ino;
    }
    if (entry.st_dev != volume) {
      SkipVolume(ChildPath(parent, name));
      return;
    }
    if (S_ISDIR(entry.st_mode)) {
      const auto identity = std::make_pair(entry.st_dev, entry.st_ino);
      const auto path = ChildPath(parent, name);
      if (directories.count(identity))
        Omit(path, "Directory already visited");
      else if (Push(stack, name, path, &entry)) {
        directories.insert(identity);
        Add(&FolderSizeCounts::folders);
      }
      return;
    }
    if (S_ISLNK(entry.st_mode)) {
      Add(&FolderSizeCounts::symlinks);
      return;
    }
    if (!S_ISREG(entry.st_mode)) {
      Add(&FolderSizeCounts::special);
      return;
    }
    if (immediate)
      current->oldRegularFile = AgeBand(entry.st_mtim, scanTime) == 2;
    const auto key = std::make_pair(entry.st_dev, entry.st_ino);
    auto previous = lastSubtree.find(key);
    const bool first = previous == lastSubtree.end();
    if (entry.st_size < 0 ||
        (first && uintmax_t(entry.st_size) > std::numeric_limits<uint64_t>::max() - result.bytes) ||
        ((first || previous->second != current) &&
         uintmax_t(entry.st_size) > std::numeric_limits<uint64_t>::max() - current->subtreeBytes)) {
      Omit(ChildPath(parent, name), "File size unavailable or total too large");
      return;
    }
    if (first || previous->second != current)
      current->subtreeBytes += uint64_t(entry.st_size);
    if (!first) {
      previous->second = current;
      Add(&FolderSizeCounts::duplicateLinks);
      return;
    }
    lastSubtree.emplace(key, current);
    Add(&FolderSizeCounts::bytes, uint64_t(entry.st_size));
    Add(&FolderSizeCounts::files);
    result.ages.Count(entry.st_mtim, scanTime, uint64_t(entry.st_size));
  }
};
} // namespace

std::vector<size_t> FolderSizeResult::RankedFolders() const {
  std::vector<size_t> order;
  if (rootChanged) return order;
  for (size_t i = 0; i < entries.size(); ++i)
    if (entries[i].directory) order.push_back(i);
  std::sort(order.begin(), order.end(), [&](size_t i, size_t j) {
    const auto &a = entries[i], &b = entries[j];
    if (a.Partial() != b.Partial()) return !a.Partial();
    if (!a.Partial() && a.subtreeBytes != b.subtreeBytes)
      return a.subtreeBytes > b.subtreeBytes;
    return a.name < b.name;
  });
  return order;
}

FolderSizeResult MeasureFolderSize(const std::string &path,
                                   const struct stat &expected,
                                   const std::atomic_bool &cancel) {
  return Scan(cancel).Run(path, expected);
}
} // namespace Listi
