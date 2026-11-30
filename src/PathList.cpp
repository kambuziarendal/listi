// SPDX-License-Identifier: MIT
#include "PathList.h"
#include <cerrno>
#include <cstring>
#include <cstdlib>
#include <filesystem>
#include <fcntl.h>
#include <limits.h>
#include <unistd.h>

namespace Listi {
std::string DisplayPathBytes(const std::string &path) {
  std::string result;
  for (char c : path) {
    switch (c) {
    case '\n': result += "\\n"; break;
    case '\r': result += "\\r"; break;
    case '\t': result += "\\t"; break;
    case '\\': result += "\\\\"; break;
    default: result += c;
    }
  }
  return result;
}

namespace {
void ResolveEntry(const std::string &prefix, const std::string &entry, PathListResult &result) {
  std::string path = entry.front() == '/' ? entry : prefix + entry;
  // Resolve the parent, not the last symlink: Show original selects the
  // directory entry itself. This also handles ./ names from find -print0.
  std::filesystem::path parsed(path);
  auto leaf = parsed.filename();
  char parent[PATH_MAX];
  const bool directoryItself = leaf.empty() || leaf == "." || leaf == "..";
  if (directoryItself && realpath(path.c_str(), parent))
    path = parent;
  else if (!directoryItself && realpath(parsed.parent_path().c_str(), parent))
    path = (std::filesystem::path(parent) / leaf).string();
  struct stat st;
  if (lstat(path.c_str(), &st)) {
    const int error = errno;
    result.problems.push_back(std::string(error == ENOENT || error == ENOTDIR ?
        "Missing: " : "Unavailable: ") + DisplayPathBytes(path));
  } else if (path == "/") {
    result.problems.push_back("Unavailable: / (no parent panel to reveal this entry)");
  } else {
    result.hits.push_back({path, int64_t(st.st_dev), int64_t(st.st_ino)});
  }
}
}

PathListResult ReadPathList(const SearchHit &list, const std::string &folder,
                            PathListFormat format, const std::function<bool()> &cancelled) {
  PathListResult result;
  char root[PATH_MAX];
  struct stat dir;
  if (folder.empty() || folder.front() != '/' || !realpath(folder.c_str(), root)
      || stat(root, &dir) || !S_ISDIR(dir.st_mode)) {
    result.incomplete = "Choose an accessible absolute working folder.";
    return result;
  }
  struct Input {
    int fd;
    ~Input() { if (fd >= 0) close(fd); }
  } input{open(list.path.c_str(), O_RDONLY | O_NONBLOCK | O_NOFOLLOW)};
  struct stat st;
  if (input.fd < 0 || fstat(input.fd, &st) || !S_ISREG(st.st_mode) ||
      int64_t(st.st_dev) != list.device || int64_t(st.st_ino) != list.node) {
    result.incomplete = "Selected list is unavailable, replaced or not a regular file.";
    return result;
  }
  const auto original = st;
  const std::string prefix = std::string(root) == "/" ? "/" : std::string(root) + "/";
  const char delimiter = format == PathListFormat::Lines ? '\n' : '\0';
  char buffer[8192];
  std::string entry;
  size_t count = 0;
  for (;;) {
    if (cancelled()) { result.incomplete = "Cancelled."; break; }
    ssize_t n = read(input.fd, buffer, sizeof(buffer));
    if (n < 0 && errno == EINTR) continue;
    if (n <= 0) {
      if (n < 0) result.incomplete = strerror(errno);
      else if (!entry.empty())
        result.incomplete = format == PathListFormat::Lines
            ? "Last line has no LF terminator; not imported." : "Last entry has no NUL terminator.";
      break;
    }
    for (ssize_t i = 0; i < n; ++i) {
      if (buffer[i] != delimiter) {
        if (!buffer[i]) {
          result.incomplete = "NUL byte in a line-separated path; record not imported.";
          return result;
        }
        if (entry.size() >= PATH_MAX) {
          result.incomplete = "Entry exceeds the path length limit.";
          return result;
        }
        entry += buffer[i];
        continue;
      }
      if (++count > 5000 || entry.empty()) {
        result.incomplete = entry.empty() ? "Empty path record." : "More than 5000 records.";
        return result;
      }
      ResolveEntry(prefix, entry, result);
      entry.clear();
    }
  }
  if (!fstat(input.fd, &st) && st.st_size == original.st_size &&
      st.st_mtim.tv_sec == original.st_mtim.tv_sec &&
      st.st_mtim.tv_nsec == original.st_mtim.tv_nsec)
    return result;
  result.incomplete = "List changed while being read.";
  return result;
}
}
