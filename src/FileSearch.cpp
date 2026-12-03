// SPDX-License-Identifier: MIT
#include "FileSearch.h"
#include "ArchiveJobChecks.h"
#include <algorithm>
#include <fcntl.h>
#include <string_view>
#include "UnavailableVolume.h"
#include "VirtualFile.h"
#include "NameFilter.h"
#include <Entry.h>
#include <Message.h>
#include <FindDirectory.h>
#include <Path.h>
#include <Query.h>
#include <Volume.h>
#include <cerrno>
#include <cstring>
#include <dirent.h>
#include <memory>
#include <set>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>
namespace Listi {
bool SearchRequest::WriteCriteria(BMessage &message) const {
  return message.AddString("root", root.c_str()) == B_OK &&
         message.AddString("expression", expression.c_str()) == B_OK &&
         message.AddBool("predicate", predicate) == B_OK &&
         (!content || message.AddBool("content", true) == B_OK) &&
         message.AddBool("trash", includeTrash) == B_OK &&
         WriteSearchFilters(message, filters);
}

SearchRequest SearchRequest::ReadCriteria(const BMessage &message) {
  SearchRequest request;
  request.root = message.GetString("root", "");
  request.expression = message.GetString("expression", "");
  request.predicate = message.GetBool("predicate", false);
  request.content = message.GetBool("content", false);
  request.includeTrash = message.GetBool("trash", false);
  request.filters = ReadSearchFilters(message);
  return request;
}

namespace {
bool Within(const std::string &path, const std::string &root) {
  return path == root || (root == "/" && path[0] == '/') ||
         path.compare(0, root.size() + 1, root + "/") == 0;
}
struct Pending {
  std::string path;
  struct stat identity;
  unsigned depth;
};

constexpr size_t contentChunk = 64 * 1024;
enum class ContentResult { Match, Miss, Skipped, Cancelled };

ContentResult SearchContents(int directory, const std::string &path,
                             const struct stat &listed, const std::string &needle,
                             std::string &buffer, const std::function<bool()> &proceed) {
  const char *leaf = path.c_str() + path.rfind('/') + 1;
  ArchiveJobChecks::FD fd(openat(directory, leaf, O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK));
  struct stat current;
  if (fd.n < 0 || fstat(fd.n, &current) || !ArchiveJobChecks::Unchanged(listed, current))
    return ContentResult::Skipped;

  size_t carry = 0;
  off_t remaining = listed.st_size;
  bool match = false;
  while (remaining > 0 && !match) {
    if (!proceed())
      return ContentResult::Cancelled;
    const auto count = read(fd.n, buffer.data() + carry, std::min<off_t>(remaining, contentChunk));
    if (count < 0 && errno == EINTR)
      continue;
    if (count <= 0)
      return ContentResult::Skipped;
    remaining -= count;
    const size_t length = carry + count;
    match = std::string_view(buffer.data(), length).find(needle) != std::string_view::npos;
    carry = std::min(length, needle.size() - 1);
    if (!match && carry)
      memmove(buffer.data(), buffer.data() + length - carry, carry);
  }
  if (lstat(path.c_str(), &current) || !ArchiveJobChecks::Unchanged(listed, current))
    return ContentResult::Skipped;
  return match ? ContentResult::Match : ContentResult::Miss;
}

}
bool SameSearchEntry(const SearchHit &hit) {
  struct stat st;
  return !lstat(hit.path.c_str(), &st) && st.st_dev == hit.device &&
         st.st_ino == hit.node;
}
SearchSummary SearchFiles(const SearchRequest &request,
                          const std::function<bool()> &proceed,
                          const std::function<bool(const SearchHit &)> &deliver,
                          BQuery *liveQuery) {
  SearchSummary out;
  CompiledSearchFilters filters;
  try {
    filters = CompileSearchFilters(request.filters);
  } catch (const std::exception &e) {
    out.error = e.what();
    return out;
  }
  auto alive = [&] {
    if (!proceed())
      out.cancelled = true;
    return !out.cancelled;
  };
  if (!alive())
    return out;
  if (request.root.empty() || request.root[0] != '/' ||
      (request.flat && request.predicate) ||
      (request.content && (request.flat || request.predicate || request.expression.empty())) ||
      (request.expression.empty() &&
       (request.predicate || (!request.flat && !filters.active))) ||
      request.expression.size() > 4096 ||
      request.expression.find('\0') != std::string::npos ||
      request.root.find('\0') != std::string::npos || !request.resultLimit ||
      !request.visitLimit || (request.predicate && !request.volumeVisitLimit)) {
    out.error =
        "Choose a local folder and a name, file filter or BFS formula (up to 4096 bytes).";
    return out;
  }
  char resolved[PATH_MAX];
  struct stat rootStat;
  if (InterruptedVolumes().ContainsResolved(request.root)) {
    out.error = kUnavailableVolumeText;
    return out;
  }
  if (!realpath(request.root.c_str(), resolved) || stat(resolved, &rootStat)) {
    out.error = strerror(errno);
    return out;
  }
  if (!S_ISDIR(rootStat.st_mode)) {
    out.error = "Search scope is not a folder.";
    return out;
  }
  std::string root = resolved;
  BVolume volume(rootStat.st_dev);
  if (volume.InitCheck() != B_OK || !volume.IsPersistent() ||
      volume.IsShared()) {
    out.error = "Choose a folder on a persistent local volume.";
    return out;
  }
  BPath trashPath;
  std::string trash;
  if (find_directory(B_TRASH_DIRECTORY, &trashPath, false, &volume) == B_OK)
    trash = trashPath.Path();
  auto excluded = [&](const std::string &path) {
    return !request.includeTrash && !trash.empty() && Within(path, trash);
  };
  if (excluded(root)) {
    out.error = "This scope is in Trash. Enable Include Trash to search it.";
    return out;
  }
  std::string buffer;
  if (request.content)
    buffer.resize(contentChunk + request.expression.size() - 1);
  auto accept = [&](const std::string &path, const struct stat &st,
                    const std::string &relativeFolder, int directory = -1) {
    if (!alive())
      return false;
    if (!filters.Matches(path, st))
      return true;
    if (request.content) {
      switch (SearchContents(directory, path, st, request.expression, buffer, alive)) {
      case ContentResult::Skipped: ++out.skipped; return true;
      case ContentResult::Miss: return true;
      case ContentResult::Cancelled: return false;
      case ContentResult::Match: break;
      }
    }
    if (out.matched >= request.resultLimit) {
      out.limited = true;
      return false;
    }
    if (!deliver({path, st.st_dev, st.st_ino, relativeFolder, st.st_size, st.st_mtime})) {
      out.cancelled = true;
      return false;
    }
    ++out.matched;
    return true;
  };
  if (request.predicate) {
    if (!volume.KnowsQuery()) {
      out.error = "This volume does not support BFS queries.";
      return out;
    }
    BQuery snapshot;
    BQuery &query = liveQuery ? *liveQuery : snapshot;
    status_t status = query.SetVolume(&volume);
    if (status == B_OK)
      status = query.SetPredicate(request.expression.c_str());
    if (status == B_OK && alive())
      status = query.Fetch();
    if (!alive())
      return out;
    if (status != B_OK) {
      out.error = std::string("BFS query: ") + strerror(status);
      return out;
    }
    BEntry entry;
    while (alive()) {
      status = query.GetNextEntry(&entry, false);
      if (status == B_ENTRY_NOT_FOUND)
        break;
      if (status != B_OK) {
        out.error = std::string("BFS results: ") + strerror(status);
        break;
      }
      if (out.volumeVisited >= request.volumeVisitLimit) {
        out.limited = true;
        out.error = "BFS searches the whole volume. Its scan limit was reached; "
                    "matches in the selected folder may be missing.";
        break;
      }
      ++out.volumeVisited;
      BPath path;
      struct stat st;
      if (entry.GetPath(&path) != B_OK) {
        ++out.skipped;
        continue;
      }
      if (!Within(path.Path(), root) || path.Path() == root ||
          excluded(path.Path()))
        continue;
      if (out.visited >= request.visitLimit) {
        out.limited = true;
        out.error = "The search limit for the selected folder was reached.";
        break;
      }
      ++out.visited;
      if (InterruptedVolumes().Contains(path.Path())) {
        ++out.skipped;
        continue;
      }
      if (IsListiPrivateEntry(path.Path()))
        continue;
      if (lstat(path.Path(), &st) != 0) {
        ++out.skipped;
        continue;
      }
      if (st.st_dev != rootStat.st_dev)
        continue;
      if (!accept(path.Path(), st, {}))
        break;
    }
    return out;
  }
  const auto needle = request.content ? std::string() : FoldName(request.expression);
  std::vector<Pending> pending{{root, rootStat, 0}};
  std::set<ino_t> seen;
  while (!pending.empty() && alive() && !out.limited) {
    Pending current = pending.back();
    pending.pop_back();
    if (InterruptedVolumes().Contains(current.path)) {
      ++out.skipped;
      continue;
    }
    std::unique_ptr<DIR, decltype(&closedir)> dir(opendir(current.path.c_str()),
                                                  closedir);
    if (!dir) {
      if (current.depth == 0)
        out.error = strerror(errno);
      else
        ++out.skipped;
      continue;
    }
    struct stat opened;
    if (fstat(dirfd(dir.get()), &opened) || opened.st_dev != rootStat.st_dev ||
        opened.st_ino != current.identity.st_ino) {
      ++out.skipped;
      continue;
    }
    if (!seen.insert(opened.st_ino).second)
      continue;
    std::string folder;
    if (request.flat)
      folder = current.depth == 0
                   ? "."
                   : current.path.substr(root == "/" ? 1 : root.size() + 1);
    while (alive()) {
      errno = 0;
      auto item = readdir(dir.get());
      if (!item) {
        if (errno)
          ++out.skipped;
        break;
      }
      if (!strcmp(item->d_name, ".") || !strcmp(item->d_name, ".."))
        continue;
      if (out.visited >= request.visitLimit) {
        out.limited = true;
        break;
      }
      ++out.visited;
      std::string path =
          current.path + (current.path == "/" ? "" : "/") + item->d_name;
      if (excluded(path))
        continue;
      if (InterruptedVolumes().Contains(path)) {
        ++out.skipped;
        continue;
      }
      if (IsListiPrivateEntry(path))
        continue;
      struct stat st;
      if (lstat(path.c_str(), &st)) {
        ++out.skipped;
        continue;
      }
      // A mounted volume is explicitly outside this search, not an unreadable entry.
      if (st.st_dev != rootStat.st_dev)
        continue;
      if (((!request.flat && !request.content) || S_ISREG(st.st_mode)) &&
          (needle.empty() ||
           FoldName(item->d_name).find(needle) != std::string::npos) &&
          !accept(path, st, folder, dirfd(dir.get())))
        break;
      // Never recurse through symlinks or other mounted volumes. Bound depth,
      // visited entries and result storage, reporting all truncation explicitly.
      if (S_ISDIR(st.st_mode)) {
        if (current.depth >= 256 || pending.size() >= 4096)
          ++out.skipped;
        else
          pending.push_back({path, st, current.depth + 1});
      }
    }
  }
  return out;
}
} // namespace Listi
