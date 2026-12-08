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

PathListResult ResolvePastedPaths(std::string_view text, const std::string &folder,
                                  const std::function<bool()> &cancelled, PathListFormat format) {
  PathListResult result;
  const bool lines = format == PathListFormat::Lines;
  if (text.empty() || text.size() > MaxPastedPathBytes || (lines ? text.find('\0') != text.npos : text.back() != '\0')) {
    result.incomplete = lines ? "Expected nonempty plain text up to 1 MiB without NUL bytes."
                              : "Expected nonempty NUL-terminated paths up to 1 MiB.";
    return result;
  }
  char root[PATH_MAX];
  struct stat dir;
  if (folder.empty() || folder.front() != '/' || !realpath(folder.c_str(), root) ||
      stat(root, &dir) || !S_ISDIR(dir.st_mode)) {
    result.incomplete = "Working folder is unavailable.";
    return result;
  }
  const std::string prefix = std::string(root) == "/" ? "/" : std::string(root) + "/";
  size_t count = 0;
  while (!text.empty()) {
    if (cancelled()) { result.incomplete = "Cancelled."; break; }
    const auto end = text.find(lines ? '\n' : '\0');
    auto line = text.substr(0, end);
    if (lines && end != text.npos && !line.empty() && line.back() == '\r') line.remove_suffix(1);
    if (line.empty() || line.size() >= PATH_MAX || ++count > 5000) {
      result.incomplete = "Empty or overlong path, or more than 5000 paths.";
      break;
    }
    ResolveEntry(prefix, std::string(line), result);
    if (end == text.npos) break;
    text.remove_prefix(end + 1);
  }
  return result;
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
  auto recordError = [&](const char *detail) {
    return "Record " + std::to_string(count + 1) + ": " + detail;
  };
  for (;;) {
    if (cancelled()) { result.incomplete = "Cancelled."; break; }
    ssize_t n = read(input.fd, buffer, sizeof(buffer));
    if (n < 0 && errno == EINTR) continue;
    if (n <= 0) {
      if (n < 0) result.incomplete = strerror(errno);
      else if (!entry.empty())
        result.incomplete = recordError(format == PathListFormat::Lines
            ? "Last line has no LF terminator; not imported." : "Last entry has no NUL terminator.");
      break;
    }
    for (ssize_t i = 0; i < n; ++i) {
      if (buffer[i] != delimiter) {
        if (!buffer[i]) {
          result.incomplete = recordError("NUL byte in a line-separated path; record not imported.");
          return result;
        }
        if (entry.size() >= PATH_MAX) {
          result.incomplete = recordError("Entry exceeds the path length limit.");
          return result;
        }
        entry += buffer[i];
        continue;
      }
      if (count >= 5000 || entry.empty()) {
        result.incomplete = recordError(entry.empty() ? "Empty path record." : "More than 5000 records.");
        return result;
      }
      ++count;
      ResolveEntry(prefix, entry, result);
      entry.clear();
    }
  }
  if (!fstat(input.fd, &st) && st.st_size == original.st_size &&
      st.st_mtim.tv_sec == original.st_mtim.tv_sec &&
      st.st_mtim.tv_nsec == original.st_mtim.tv_nsec &&
      st.st_ctim.tv_sec == original.st_ctim.tv_sec &&
      st.st_ctim.tv_nsec == original.st_ctim.tv_nsec)
    return result;
  result.incomplete = "List changed while being read.";
  return result;
}
}
