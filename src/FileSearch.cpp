// SPDX-License-Identifier: MIT
#include "FileSearch.h"
#include "ContentSearchIndex.h"
#include "OdtBodySearch.h"
#include <fs_info.h>
#include <fs_index.h>
#include "ArchiveJobChecks.h"
#include "DisplayPathBytes.h"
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
#include <ctime>
#include <dirent.h>
#include <map>
#include <memory>
#include <set>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>
namespace Listi {
bool SearchRequest::ValidSecondRoot() const {
  return secondRoot.empty() || (!predicate && !flat && secondRoot.front() == '/' &&
      secondRoot.size() < PATH_MAX && secondRoot.find('\0') == std::string::npos);
}

bool SearchRequest::WriteCriteria(BMessage &message) const {
  return ValidSecondRoot() && message.AddString("root", root.c_str()) == B_OK &&
         (secondRoot.empty() || message.AddString("secondRoot", secondRoot.c_str()) == B_OK) &&
         message.AddString("expression", expression.c_str()) == B_OK &&
         message.AddBool("predicate", predicate) == B_OK &&
         (!content || message.AddBool("content", true) == B_OK) &&
         (!contentIndex || message.AddBool("contentIndex", true) == B_OK) &&
         message.AddBool("trash", includeTrash) == B_OK &&
         WriteSearchFilters(message, filters);
}

SearchRequest SearchRequest::ReadCriteria(const BMessage &message) {
  SearchRequest request;
  request.root = message.GetString("root", "");
  request.expression = message.GetString("expression", "");
  request.predicate = message.GetBool("predicate", false);
  request.content = message.GetBool("content", false);
  request.contentIndex = request.content && message.GetBool("contentIndex", false);
  request.includeTrash = message.GetBool("trash", false);
  type_code type;
  int32 count;
  const auto secondScope = message.GetInfo("secondRoot", &type, &count);
  if (secondScope != B_NAME_NOT_FOUND) {
    const char *path;
    if (secondScope != B_OK || type != B_STRING_TYPE || count != 1 ||
        message.FindString("secondRoot", &path) != B_OK || !*path)
      throw std::runtime_error("Invalid recorded second search folder.");
    request.secondRoot = path;
    if (!request.ValidSecondRoot())
      throw std::runtime_error("A second folder requires a one-shot local name or content search.");
  }
  request.filters = ReadSearchFilters(message);
  return request;
}

void SearchSummary::RecordSkip(const std::string &path, const char *reason, int errorCode) {
  ++skipped;
  if (!firstSkipped.empty()) return;

  // Bound the escaped result even if a failed lookup encountered a long
  // path. Keep the leaf and don't start in the middle of a UTF-8 character.
  constexpr size_t pathLimit = 512;
  size_t start = path.size() > pathLimit ? path.size() - pathLimit : 0;
  while (start && start < path.size() && (static_cast<unsigned char>(path[start]) & 0xc0) == 0x80)
    ++start;
  firstSkipped = reason;
  if (errorCode)
    firstSkipped += std::string(": ") + strerror(errorCode);
  firstSkipped += " (";
  if (start) firstSkipped += "…";
  firstSkipped += DisplayPathBytes(path.substr(start)) + ")";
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
struct SearchIdentities {
  using Node = std::pair<dev_t, ino_t>;
  std::set<Node> folders;
  std::map<std::string, Node> reportedPaths;
};

constexpr size_t contentChunk = 64 * 1024;
enum class ContentResult { Match, Miss, Skipped, Cancelled };

ContentResult SearchContents(int directory, const std::string &path,
                             const struct stat &listed, const std::string &needle,
                             std::string &buffer, const std::function<bool()> &proceed,
                             SearchSummary &summary, ContentSearchIndex &index) {
  auto skip = [&](const char *reason, int errorCode = 0) {
    summary.RecordSkip(path, reason, errorCode);
    return ContentResult::Skipped;
  };
  const char *leaf = path.c_str() + path.rfind('/') + 1;
  ArchiveJobChecks::FD fd(openat(directory, leaf, O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK));
  struct stat current;
  if (fd.n < 0)
    return skip("Could not open file", errno);
  if (fstat(fd.n, &current))
    return skip("Could not verify file", errno);
  if (!ArchiveJobChecks::Unchanged(listed, current))
    return skip("File changed while searching");

  const bool odt = path.size() >= 4 && FoldName(path.substr(path.size() - 4)) == ".odt";
  using Representation = ContentSearchIndex::Representation;
  const std::string revision = index.Available() && needle.size() >= 3
      ? ContentSearchIndex::Revision(path, current, odt ? Representation::OdtParagraphs : Representation::RawBytes)
      : std::string();
  const auto lookup = index.Check(revision, needle);
  const bool ruledOut = lookup == ContentSearchIndex::Lookup::Absent;
  const bool build = !revision.empty() && lookup == ContentSearchIndex::Lookup::Unknown;
  ContentSearchIndex::Signature signature{};
  bool match = false;
  if (!ruledOut && odt) {
    OdtParagraphVisitor collect;
    if (build) collect = [&](std::string_view paragraph) { ContentSearchIndex::Include(signature, paragraph); };
    ++summary.odtExtractions;
    const auto result = SearchOdtBody(fd.n, current.st_size, needle, proceed, collect);
    if (result == OdtMatch::Cancelled) return ContentResult::Cancelled;
    if (result == OdtMatch::Unreadable) return skip("Could not extract supported ODT body text");
    match = result == OdtMatch::Yes;
  } else if (!ruledOut) {
    std::string indexedBytes; // Only for a cold signature; bounded by MaxDocument.
    if (build) indexedBytes.reserve(current.st_size);
    size_t carry = 0;
    off_t remaining = listed.st_size;
    while (remaining > 0 && (!match || build)) {
      if (!proceed())
        return ContentResult::Cancelled;
      const auto count = read(fd.n, buffer.data() + carry, std::min<off_t>(remaining, contentChunk));
      if (count < 0 && errno == EINTR)
        continue;
      if (count < 0)
        return skip("Could not read file", errno);
      if (!count)
        return skip("File ended before its listed size");
      if (build) indexedBytes.append(buffer.data() + carry, count);
      remaining -= count;
      const size_t length = carry + count;
      match = match || std::string_view(buffer.data(), length).find(needle) != std::string_view::npos;
      carry = std::min(length, needle.size() - 1);
      if (!match && carry)
        memmove(buffer.data(), buffer.data() + length - carry, carry);
    }
    if (build) signature = ContentSearchIndex::Summarize(indexedBytes);
  }
  if (!proceed()) return ContentResult::Cancelled;
  if (lstat(path.c_str(), &current))
    return skip("Could not recheck file", errno);
  if (!ArchiveJobChecks::Unchanged(listed, current))
    return skip("File changed while searching");
  if (ruledOut) ++summary.indexRuledOut;
  if (build && index.Put(revision, signature)) ++summary.indexBuilt;
  return match ? ContentResult::Match : ContentResult::Miss;
}

}
bool SameSearchEntry(const SearchHit &hit) {
  struct stat st;
  return !lstat(hit.path.c_str(), &st) && st.st_dev == hit.device &&
         st.st_ino == hit.node;
}
// A failed or capped whole-volume query falls back to a bounded home walk.
static bool ScanRecentIndex(const SearchRequest &request, BVolume &volume,
                            const std::string &root, time_t cutoff,
                            const std::function<bool()> &alive,
                            const std::function<bool(const std::string &)> &excluded,
                            const std::function<void(const std::string &, const struct stat &,
                                                     const std::string &)> &accept,
                            SearchSummary &out) {
  index_info index;
  if (!volume.KnowsQuery() ||
      fs_stat_index(volume.Device(), "last_modified", &index) != B_OK ||
      index.type != B_INT64_TYPE)
    return false;
  BQuery query;
  if (query.SetVolume(&volume) != B_OK ||
      query.PushAttr("last_modified") != B_OK ||
      query.PushInt64(cutoff) != B_OK || query.PushOp(B_GE) != B_OK ||
      query.Fetch() != B_OK)
    return false;

  // GetNextRef/GetNextEntry collapse a read failure to end-of-query.
  alignas(struct dirent) char buffer[sizeof(struct dirent) + B_FILE_NAME_LENGTH];
  auto *entry = reinterpret_cast<struct dirent *>(buffer);
  while (alive()) {
    const int32 count = query.GetNextDirents(entry, sizeof(buffer), 1);
    if (count == 0)
      return true;
    if (count != 1 || out.volumeVisited >= request.volumeVisitLimit)
      return false;
    ++out.volumeVisited;
    entry_ref ref(entry->d_pdev, entry->d_pino, entry->d_name);
    BEntry candidate(&ref, false);
    BPath path;
    if (candidate.GetPath(&path) != B_OK)
      return false;
    const std::string name = path.Path();
    if (name == root || !Within(name, root) || excluded(name))
      continue;
    if (out.visited >= request.visitLimit)
      return false;
    ++out.visited;
    if (InterruptedVolumes().Contains(name))
      return false;
    if (IsListiPrivateEntry(name))
      continue;
    struct stat st;
    if (candidate.GetStat(&st) != B_OK || st.st_dev != volume.Device() ||
        st.st_ino != entry->d_ino)
      return false;
    if (!S_ISREG(st.st_mode))
      continue;
    // Do not accept an entry whose visible path now aliases another parent.
    char resolved[PATH_MAX];
    if (!realpath(name.c_str(), resolved) || name != resolved)
      return false;
    BPath parent;
    if (path.GetParent(&parent) != B_OK)
      return false;
    accept(name, st, parent.Path());
  }
  return true; // Cancelled, so do not start a fallback scan.
}

static void ScanSearchRoot(const SearchRequest &request, const std::string &requestedRoot,
                           const CompiledSearchFilters &filters,
                           const std::function<bool()> &alive,
                           const std::function<bool(const SearchHit &)> &deliver,
                           BQuery *liveQuery, SearchSummary &out,
                           SearchIdentities &seen) {
  char resolved[PATH_MAX];
  struct stat rootStat;
  if (InterruptedVolumes().ContainsResolved(requestedRoot)) {
    out.error = kUnavailableVolumeText;
    return;
  }
  if (!realpath(requestedRoot.c_str(), resolved) || stat(resolved, &rootStat)) {
    out.error = strerror(errno);
    return;
  }
  if (!S_ISDIR(rootStat.st_mode)) {
    out.error = "Search scope is not a folder.";
    return;
  }
  std::string root = resolved;
  BVolume volume(rootStat.st_dev);
  if (volume.InitCheck() != B_OK || !volume.IsPersistent() ||
      volume.IsShared()) {
    out.error = "Choose a folder on a persistent local volume.";
    return;
  }
  BPath trashPath;
  std::string trash;
  if (find_directory(B_TRASH_DIRECTORY, &trashPath, false, &volume) == B_OK)
    trash = trashPath.Path();
  const std::string config = root + (root == "/" ? "config" : "/config");
  auto excluded = [&](const std::string &path) {
    return ((!request.includeTrash || request.recentlyModified) &&
            !trash.empty() && Within(path, trash)) ||
           (request.recentlyModified && Within(path, config));
  };
  if (excluded(root)) {
    out.error = "This scope is in Trash. Enable Include Trash to search it.";
    return;
  }
  // Use revision shortcuts only on BFS, whose timestamps include subsecond changes.
  fs_info volumeInfo;
  const bool bfs = (request.recentlyModified || (request.content && request.contentIndex)) &&
      fs_stat_dev(rootStat.st_dev, &volumeInfo) == 0 && !strcmp(volumeInfo.fsh_name, "bfs");
  const bool useIndex = request.content && request.contentIndex && bfs;
  ContentSearchIndex index(useIndex ? ContentSearchIndex::DefaultPath() : std::string());
  std::string buffer;
  if (request.content)
    buffer.resize(contentChunk + request.expression.size() - 1);
  const auto newer = [](const SearchHit &a, const SearchHit &b) {
    if (a.modified != b.modified)
      return a.modified > b.modified;
    if (a.modifiedNanoseconds != b.modifiedNanoseconds)
      return a.modifiedNanoseconds > b.modifiedNanoseconds;
    return a.path < b.path;
  };
  std::vector<SearchHit> newest;
  const time_t now = request.recentlyModified ? time(nullptr) : 0;
  if (request.recentlyModified && now == time_t(-1)) {
    out.error = "Could not read the current time.";
    return;
  }
  constexpr time_t sevenDays = 7 * 24 * 60 * 60;
  auto accept = [&](const std::string &path, const struct stat &st,
                    const std::string &relativeFolder, int directory = -1) {
    if (!alive())
      return false;
    if (request.recentlyModified) {
      if (st.st_mtime < now - sevenDays || st.st_mtime > now)
        return true;
      SearchHit hit{path, st.st_dev, st.st_ino, relativeFolder,
                    st.st_size, st.st_mtime, st.st_mtim.tv_nsec};
      // Keep the *newest* bounded set regardless of traversal order.
      if (newest.size() == request.resultLimit) {
        out.capped = true;
        if (!newer(hit, newest.front()))
          return true;
        std::pop_heap(newest.begin(), newest.end(), newer);
        newest.back() = std::move(hit);
      } else
        newest.push_back(std::move(hit));
      std::push_heap(newest.begin(), newest.end(), newer);
      return true;
    }
    if (!filters.Matches(path, st))
      return true;
    if (request.content) {
      switch (SearchContents(directory, path, st, request.expression, buffer, alive, out, index)) {
      case ContentResult::Skipped:
      case ContentResult::Miss: return true;
      case ContentResult::Cancelled: return false;
      case ContentResult::Match: break;
      }
    }
    if (!request.secondRoot.empty()) {
      const auto previous = seen.reportedPaths.find(path);
      if (previous != seen.reportedPaths.end()) {
        if (previous->second != SearchIdentities::Node{st.st_dev, st.st_ino})
          out.RecordSkip(path, "Entry changed while searching");
        return true;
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
    if (!request.secondRoot.empty())
      seen.reportedPaths.emplace(path, SearchIdentities::Node{st.st_dev, st.st_ino});
    ++out.matched;
    return true;
  };
  auto deliverRecent = [&] {
    if (out.cancelled)
      return;
    std::sort_heap(newest.begin(), newest.end(), newer);
    for (const auto &hit : newest) {
      if (!alive())
        break;
      if (!SameSearchEntry(hit)) {
        out.RecordSkip(hit.path, "File changed while searching");
        continue;
      }
      if (!deliver(hit)) {
        out.cancelled = true;
        break;
      }
      ++out.matched;
    }
  };
  if (request.recentlyModified && bfs && alive()) {
    if (ScanRecentIndex(request, volume, root, now - sevenDays, alive, excluded,
                        [&](const auto &path, const auto &st, const auto &parent) {
                          accept(path, st, parent);
                        }, out)) {
      out.recentIndex = !out.cancelled;
      deliverRecent();
      return;
    }
    newest.clear();
    out.visited = 0;
    out.capped = false;
  }
  if (request.predicate || request.indexedName) {
    if (!volume.KnowsQuery()) {
      out.error = "This volume does not support BFS queries.";
      return;
    }
    BQuery snapshot;
    BQuery &query = liveQuery ? *liveQuery : snapshot;
    status_t status = query.SetVolume(&volume);
    const auto folded = request.indexedName ? FoldName(request.expression) : std::string();
    if (request.indexedName && status == B_OK) {
      // BFS patterns and BQuery's space handling are not literal. Narrow the
      // index with a safe fragment, then verify the actual leaf, never content.
      std::string fragment, longest;
      for (unsigned char c : request.expression) {
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
            (c >= '0' && c <= '9') || c == '-' || c == '_') {
          if (fragment.size() < 32) fragment += char(c);
          if (fragment.size() > longest.size()) longest = fragment;
        } else fragment.clear();
      }
      status = query.PushAttr("name");
      if (status == B_OK)
        status = query.PushString(longest.empty() ? "*" : longest.c_str(), true);
      if (status == B_OK)
        status = query.PushOp(longest.empty() ? B_EQ : B_CONTAINS);
    } else if (status == B_OK)
      status = query.SetPredicate(request.expression.c_str());
    if (status == B_OK && alive())
      status = query.Fetch();
    if (!alive())
      return;
    if (status != B_OK) {
      out.error = std::string("BFS query: ") + strerror(status);
      return;
    }
    alignas(struct dirent) char buffer[sizeof(struct dirent) + B_FILE_NAME_LENGTH];
    auto *record = reinterpret_cast<struct dirent *>(buffer);
    while (alive()) {
      BEntry entry;
      if (request.indexedName) {
        const int32 count = query.GetNextDirents(record, sizeof(buffer), 1);
        if (count == 0)
          break;
        status = count == 1 ? B_OK : (count < 0 ? count : B_ERROR);
      } else {
        status = query.GetNextEntry(&entry, false);
        if (status == B_ENTRY_NOT_FOUND)
          break;
      }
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
      if (request.indexedName) {
        if (FoldName(record->d_name).find(folded) == std::string::npos)
          continue;
        entry_ref ref(record->d_pdev, record->d_pino, record->d_name);
        if (entry.SetTo(&ref, false) != B_OK) {
          ++out.skipped;
          continue;
        }
      }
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
      if (request.indexedName && (!S_ISREG(st.st_mode) || st.st_ino != record->d_ino))
        continue;
      if (!accept(path.Path(), st, {}))
        break;
    }
    return;
  }
  const auto needle = request.content ? std::string() : FoldName(request.expression);
  std::vector<Pending> pending{{root, rootStat, 0}};
  while (!pending.empty() && alive() && !out.limited) {
    Pending current = pending.back();
    pending.pop_back();
    if (InterruptedVolumes().Contains(current.path)) {
      out.RecordSkip(current.path, kUnavailableVolumeText);
      continue;
    }
    std::unique_ptr<DIR, decltype(&closedir)> dir(opendir(current.path.c_str()),
                                                  closedir);
    if (!dir) {
      if (current.depth == 0)
        out.error = strerror(errno);
      else
        out.RecordSkip(current.path, "Could not open folder", errno);
      continue;
    }
    struct stat opened;
    if (fstat(dirfd(dir.get()), &opened)) {
      out.RecordSkip(current.path, "Could not verify folder", errno);
      continue;
    }
    if (opened.st_dev != rootStat.st_dev || opened.st_ino != current.identity.st_ino) {
      out.RecordSkip(current.path, "Folder changed while searching");
      continue;
    }
    if (!seen.folders.emplace(opened.st_dev, opened.st_ino).second)
      continue;
    std::string folder;
    if (request.recentlyModified)
      folder = current.path;
    else if (request.flat)
      folder = current.depth == 0
                   ? "."
                   : current.path.substr(root == "/" ? 1 : root.size() + 1);
    while (alive()) {
      errno = 0;
      auto item = readdir(dir.get());
      if (!item) {
        if (errno)
          out.RecordSkip(current.path, "Could not read folder", errno);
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
        out.RecordSkip(path, kUnavailableVolumeText);
        continue;
      }
      if (IsListiPrivateEntry(path))
        continue;
      struct stat st;
      if (request.recentlyModified
              ? fstatat(dirfd(dir.get()), item->d_name, &st, AT_SYMLINK_NOFOLLOW)
              : lstat(path.c_str(), &st)) {
        out.RecordSkip(path, "Could not inspect entry", errno);
        continue;
      }
      // Mounted volumes are deliberately outside search scope.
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
        if (current.depth >= 256)
          out.RecordSkip(path, "Folder depth limit reached");
        else if (pending.size() >= 4096)
          out.RecordSkip(path, "Pending folder limit reached");
        else
          pending.push_back({path, st, current.depth + 1});
      }
    }
  }
  if (request.recentlyModified)
    deliverRecent();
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
  const bool twoFolders = !request.secondRoot.empty();
  const auto localPath = [](const std::string &path) {
    return !path.empty() && path.front() == '/' && path.find('\0') == std::string::npos;
  };
  if (!request.ValidSecondRoot() || (twoFolders && liveQuery)) {
    out.error = "A second folder requires a one-shot local name or content search.";
    return out;
  }
  if (!localPath(request.root) ||
      (request.indexedName && (request.flat || request.predicate || request.content || twoFolders || liveQuery)) ||
      (request.recentlyModified && (!request.flat || twoFolders)) ||
      (request.flat && request.predicate) ||
      (request.content && (request.flat || request.predicate || request.expression.empty())) ||
      (request.expression.empty() &&
       (request.predicate || (!request.flat && !filters.active))) ||
      request.expression.size() > 4096 ||
      request.expression.find('\0') != std::string::npos ||
      !request.resultLimit ||
      !request.visitLimit || (request.predicate && !request.volumeVisitLimit)) {
    out.error =
        "Choose a local folder and a name, file filter or BFS formula (up to 4096 bytes).";
    return out;
  }
  // Both roots share the same result/visit budget and only verified opened
  // directories enter the set. Nested roots on another volume are still
  // visited when selected explicitly, rather than collapsed by path prefix.
  SearchIdentities seen;
  const auto scan = [&](const std::string &path) {
    ScanSearchRoot(request, path, filters, alive, deliver, liveQuery, out, seen);
    if (twoFolders && !out.error.empty()) {
      out.RecordSkip(path, out.error.c_str());
      out.error.clear();
    }
  };
  scan(request.root);
  if (twoFolders && request.secondRoot != request.root && !out.cancelled && !out.limited && alive())
    scan(request.secondRoot);
  return out;
}
} // namespace Listi
