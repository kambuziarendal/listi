// SPDX-License-Identifier: MIT
#include "FileSearch.h"
#include "DisplayPathBytes.h"
#include "UnavailableVolume.h"
#include "VirtualFile.h"
#include <Application.h>
#include <algorithm>
#include <Entry.h>
#include <Message.h>
#include <FindDirectory.h>
#include <fs_index.h>
#include <Node.h>
#include <Path.h>
#include <Query.h>
#include <Volume.h>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <fstream>
#include <ctime>
#include <fcntl.h>
#include <iostream>
#include <sys/stat.h>
#include <unistd.h>
#include <utility>
#include <vector>
using namespace Listi;
namespace {
// Real BFS setup and entries; only the order of the query cursor is supplied
// by the fixture, since the OS does not promise an enumeration order.
class OrderedQuery : public BQuery {
public:
  explicit OrderedQuery(std::vector<std::string> paths) : entries(std::move(paths)) {}
  status_t GetNextEntry(BEntry *entry, bool traverse) override {
    if (next == entries.size())
      return B_ENTRY_NOT_FOUND;
    return entry->SetTo(entries[next++].c_str(), traverse);
  }
private:
  std::vector<std::string> entries;
  size_t next = 0;
};
}

int main() {
  BApplication app("application/x-vnd.Kambuzi-Listi-SearchTest");
  int checks = 0, failed = 0;
  auto check = [&](bool ok, const char *label) {
    ++checks; failed += !ok;
    std::cout << (ok ? "PASS " : "FAIL ") << label << std::endl;
  };
  char pattern[] = "/boot/home/listi-search-test-XXXXXX";
  char *created = mkdtemp(pattern);
  if (!created) return 2;
  std::string root = created, sibling = root + "-outside";
  mkdir((root + "/nested").c_str(), 0700); mkdir(sibling.c_str(), 0700);
  auto file = [](const std::string &path) { std::ofstream(path) << "synthetic search content\n"; };
  file(root + "/same.txt"); file(root + "/nested/same.txt");
  file(root + "/literal[1].txt"); file(root + "/Å space.txt"); file(sibling + "/same.txt");
  symlink(sibling.c_str(), (root + "/linked directory").c_str());
  symlink("missing", (root + "/broken link").c_str());
  std::vector<SearchHit> hits;
  SearchRequest request; request.root = root; request.expression = "same";
  auto run = [&] { hits.clear(); return SearchFiles(request, [] {return true;}, [&](const SearchHit &h) {hits.push_back(h); return true;}); };
  auto result = run();
  check(result.error.empty() && result.matched == 2 && hits.size() == 2, "recursive names find duplicate basenames in separate folders");
  check(hits[0].path != hits[1].path && SameSearchEntry(hits[0]), "results retain full original path and node identity");
  bool outside = false; for (const auto &h : hits) outside |= h.path.find(sibling) == 0;
  check(!outside, "directory symlink never traversed");
  request.indexedName = true;
  request.expression = "LITERAL[1]";
  result = run();
  check(result.error.empty() && !result.limited && hits.size() == 1 &&
            hits.front().path == root + "/literal[1].txt",
        "indexed name fragments treat brackets literally and fold ASCII case");
  request.expression = "same";
  result = run();
  check(result.error.empty() && !result.limited && hits.size() == 2 &&
            hits[0].path != hits[1].path &&
            SameSearchEntry(hits[0]) && SameSearchEntry(hits[1]),
        "indexed duplicate names retain separate identities inside the scope");
  request.indexedName = false;
  request.secondRoot = sibling;
  result = run();
  check(result.error.empty() && result.skipped == 0 && result.matched == 3 &&
            hits.back().path == sibling + "/same.txt" && SameSearchEntry(hits.back()),
        "explicit second root keeps results and their original identities from both folders");
  BMessage criteria;
  check(request.WriteCriteria(criteria) && SearchRequest::ReadCriteria(criteria).secondRoot == sibling,
        "common criteria preserve the one-shot second root for transport and Recent");
  request.resultLimit = 2;
  result = run();
  check(result.limited && result.matched == 2, "two roots share the result limit");
  request.resultLimit = 5000;
  for (const auto &overlap : {root, root + "/nested"}) {
    request.secondRoot = overlap;
    result = run();
    check(result.matched == 2 && !result.skipped && !result.limited,
          "equal or nested root does not repeat already searched results");
  }
  request.secondRoot = root + "/missing scope";
  result = run();
  check(result.error.empty() && result.matched == 2 && result.skipped == 1 &&
            result.firstSkipped.find(request.secondRoot) != std::string::npos,
        "unavailable second root is partial coverage, not a loss of first-root results");
  request.secondRoot.clear();
  // Only the in-scope file body should match, including across a read boundary.
  const std::string literal = "gap[42]*";
  const auto contentFile = root + "/nested/sample";
  const auto outsideFile = sibling + "/sample";
  std::ofstream(contentFile) << std::string(65533, 'x') << literal;
  std::ofstream(outsideFile) << literal;
  symlink(outsideFile.c_str(), (root + "/outside-file-link").c_str());
  request.expression = literal;
  check(!run().matched, "ordinary name mode does not read file contents");
  request.content = true;
  result = run();
  check(result.error.empty() && !result.skipped && result.firstSkipped.empty() && result.matched == 1 &&
            hits.size() == 1 && hits.front().path == contentFile,
        "literal text crosses blocks, excludes external files and both symlink types");
  // A root-run native audit can open mode-000 entries. Run only the denial
  // cases as an ordinary reader; the later mount and index tests keep their UID.
  const uid_t originalUid = geteuid();
  const uid_t readerUid = 65534;
  std::string permissionRoot = (originalUid == 0 ? "/boot" : root) + "/listi-search-access-XXXXXX";
  if (!mkdtemp(permissionRoot.data())) return 2;
  if (originalUid == 0 && (chown(permissionRoot.c_str(), readerUid, -1) ||
                           seteuid(readerUid))) {
    perror("prepare unprivileged search fixture");
    rmdir(permissionRoot.c_str());
    return 2;
  }
  request.root = permissionRoot;
  const std::string readableFile = permissionRoot + "/same-readable.txt";
  const std::string otherFile = permissionRoot + "/same-other.txt";
  std::ofstream(readableFile) << literal;
  file(otherFile);
  const std::string blockedFile = permissionRoot + "/blocked\ntext";
  std::ofstream(blockedFile) << literal;
  if (chmod(blockedFile.c_str(), 0000)) return 2;
  result = run();
  check(result.error.empty() && result.skipped == 1 && result.matched == 1 &&
            hits.size() == 1 && hits.front().path == readableFile &&
            result.firstSkipped.find("Could not open file") != std::string::npos &&
            result.firstSkipped.find(strerror(EACCES)) != std::string::npos &&
            result.firstSkipped.find(DisplayPathBytes(blockedFile)) != std::string::npos &&
            result.firstSkipped.find('\n') == std::string::npos,
        "blocked content is explained without dropping the valid hit");
  if (unlink(blockedFile.c_str())) return 2;

  const std::string blockedFolder = permissionRoot + "/blocked\nfolder";
  if (mkdir(blockedFolder.c_str(), 0700)) return 2;
  file(blockedFolder + "/same.txt");
  if (chmod(blockedFolder.c_str(), 0000)) return 2;
  request.content = false;
  request.expression = "same";
  result = run();
  check(result.error.empty() && result.skipped == 1 && result.matched == 2 &&
            hits.size() == 2 &&
            ((hits[0].path == readableFile && hits[1].path == otherFile) ||
             (hits[0].path == otherFile && hits[1].path == readableFile)) &&
            result.firstSkipped.find("Could not open folder") != std::string::npos &&
            result.firstSkipped.find(strerror(EACCES)) != std::string::npos &&
            result.firstSkipped.find(DisplayPathBytes(blockedFolder)) != std::string::npos &&
            result.firstSkipped.find('\n') == std::string::npos,
        "blocked folder explains incomplete name coverage and other matches are kept");
  if (chmod(blockedFolder.c_str(), 0700) || unlink((blockedFolder + "/same.txt").c_str()) ||
      rmdir(blockedFolder.c_str()))
    return 2;
  result = run();
  check(result.matched == 2 && !result.skipped && result.firstSkipped.empty(),
        "a later complete search does not reuse the previous coverage issue");
  if (unlink(readableFile.c_str()) || unlink(otherFile.c_str()) ||
      (originalUid == 0 && seteuid(originalUid)) || rmdir(permissionRoot.c_str()))
    return 2;
  request.root = root;
  request.content = true;
  request.expression = literal;
  request.filters.extension = "txt";
  check(!run().matched, "file filters also restrict content matches");
  request.filters.extension.clear();
  request.expression = "GAP[42]*";
  check(!run().matched, "literal file text is case sensitive");
  request.expression.clear();
  check(!run().error.empty(), "content mode requires nonempty text");
  request.expression = literal;
  BMessage stored;
  check(request.WriteCriteria(stored) && SearchRequest::ReadCriteria(stored).content,
        "saved criteria preserve content mode");
  request.predicate = true;
  check(!run().error.empty(), "content search cannot be a live BFS predicate");
  request.predicate = false;
  request.content = false;
  request.expression = "same";
  unlink((root + "/outside-file-link").c_str());
  unlink(outsideFile.c_str());
  unlink(contentFile.c_str());
  const auto mountpoint = root + "/other-volume";
  if (mkdir(mountpoint.c_str(), 0700) ||
      system(("mount -t ramfs " + mountpoint).c_str()) != 0)
    return 2;
  file(mountpoint + "/same.txt");
  struct stat scopeInfo{}, mountedFile{};
  check(!stat(root.c_str(), &scopeInfo) && !stat((mountpoint + "/same.txt").c_str(), &mountedFile) &&
            scopeInfo.st_dev != mountedFile.st_dev,
        "out-of-scope fixture is a matching file on another mounted device");
  result = run();
  check(result.error.empty() && !result.skipped && !result.limited && !result.cancelled &&
            result.matched == 2 && hits.size() == 2 &&
            hits[0].path != mountpoint + "/same.txt" && hits[1].path != mountpoint + "/same.txt",
        "mounted subvolume is out of scope and does not invalidate matching rows");
  if (system(("unmount " + mountpoint).c_str()) != 0 || rmdir(mountpoint.c_str()))
    return 2;
  request.expression = "SAME"; check(run().matched == 2, "case-insensitive literal name search");
  request.expression = "[1]"; check(run().matched == 1, "name search does not interpret wildcards");
  request.expression = "Å space"; check(run().matched == 1, "UTF-8 and spaces survive result identity");
  request.expression = "å space"; check(run().matched == 1, "native case folding matches UTF-8 name");
  request.expression = "broken link"; check(run().matched == 1 && SameSearchEntry(hits[0]), "broken symlink is a result, never dereferenced");
  request.expression = "same"; request.resultLimit = 1;
  result = run(); check(result.limited && result.matched == 1, "result limit explicitly incomplete, no overflow");
  request.resultLimit = 5000; request.visitLimit = 1;
  result = run(); check(result.limited && result.visited == 1, "visit limit bounds search work");
  request.visitLimit = 250000;
  result = SearchFiles(request, [] {return false;}, [&](const SearchHit &) {return false;});
  check(result.cancelled && !result.visited && !result.matched, "pre-cancelled request does not traverse");
  bool proceed = true; hits.clear();
  result = SearchFiles(request, [&] {return proceed;}, [&](const SearchHit &h) {hits.push_back(h); proceed = false; return true;});
  check(result.cancelled && hits.size() == 1, "mid-search cancellation stops before subsequent result");
  result = SearchFiles(request, [] {return true;}, [&](const SearchHit &) {return false;});
  check(result.cancelled && !result.matched, "failed delivery cannot claim complete results");
  request.root = root + "/missing"; check(!run().error.empty(), "missing root is a failure, not empty success");
  request.root = root + "/same.txt"; check(!run().error.empty(), "file root refused");
  request.root = "smb://host/share"; check(!run().error.empty(), "unsupported provider refused explicitly");
  request.root = root; request.expression = ""; check(!run().error.empty(), "empty expression refused");
  request.expression = std::string(4097, 'x'); check(!run().error.empty(), "oversized expression refused");
  request.expression = "same"; run(); auto old = hits[0];
  rename(old.path.c_str(), (old.path + ".old").c_str()); file(old.path);
  check(!SameSearchEntry(old), "replacement at same path is not original result");
  unlink(old.path.c_str()); rename((old.path + ".old").c_str(), old.path.c_str());
  std::string stage = root + "/.Listi-archive-stage-search-test";
  mkdir(stage.c_str(), 0700);
  file(stage + "/same.txt");
  struct stat stageIdentity;
  if (lstat(stage.c_str(), &stageIdentity))
    return 2;
  RegisterArchiveStage(stage, stageIdentity.st_dev, stageIdentity.st_ino);
  check(run().matched == 2, "name search excludes archive staging contents");
  request.predicate = true; request.expression = "name==\"same.txt\"";
  result = run(); check(result.error.empty() && result.matched == 2, "native BFS name predicate restricted to selected folder");
  outside = false; for (const auto &h : hits) outside |= h.path.find(sibling) == 0;
  check(!outside, "BFS folder boundary excludes sibling sharing root prefix");
  bool privateHit = false;
  for (const auto &h : hits) privateHit |= h.path.find(stage) == 0;
  check(!privateHit, "BFS results exclude staged files matching the query");
  const auto scopedBudget = request.visitLimit, volumeBudget = request.volumeVisitLimit;
  request.visitLimit = 1;
  request.volumeVisitLimit = 2;
  auto ordered = [&](std::vector<std::string> paths) {
    OrderedQuery query(std::move(paths));
    hits.clear();
    return SearchFiles(request, [] { return true; }, [&](const SearchHit &hit) {
      hits.push_back(hit);
      return true;
    }, &query);
  };
  result = ordered({sibling + "/same.txt", root + "/same.txt"});
  check(result.error.empty() && !result.limited && result.visited == 1 &&
            result.volumeVisited == 2 && hits.size() == 1 && hits[0].path == root + "/same.txt",
        "outside BFS candidate does not exhaust scoped budget; exact fit is complete");
  request.volumeVisitLimit = 1;
  result = ordered({sibling + "/same.txt", root + "/same.txt"});
  check(result.limited && result.error.find("whole volume") != std::string::npos &&
            result.visited == 0 && result.volumeVisited == 1 && hits.empty(),
        "whole-volume cutoff reports potentially missing in-folder matches");
  request.volumeVisitLimit = 3;
  result = ordered({sibling + "/same.txt", root + "/same.txt", root + "/nested/same.txt"});
  check(result.limited && result.error.find("limit for the selected folder") != std::string::npos &&
            result.visited == 1 && result.volumeVisited == 3 && hits.size() == 1,
        "in-folder candidates still obey the independent scoped limit");
  request.visitLimit = scopedBudget;
  request.volumeVisitLimit = volumeBudget;
  request.expression = "name==\".Listi-archive-stage-search-test\"";
  result = run();
  check(result.error.empty() && !result.matched,
        "BFS results exclude the staging directory itself");
  ForgetArchiveStage(stage);
  check(run().matched == 1, "unregistered staging directory is visible again");
  unlink((stage + "/same.txt").c_str());
  rmdir(stage.c_str());
  request.expression = "(name==\"same.txt\")&&(size>0)";
  result = run(); check(result.error.empty() && result.matched == 2, "native BFS typed size and AND predicate");
  request.expression = "(name==\"same.txt\")||(name==\"literal[1].txt\")";
  result = run(); check(result.error.empty() && result.matched >= 2, "native BFS OR syntax accepted");
  struct stat fixtureStat; stat(root.c_str(), &fixtureStat);
  std::string index = "Listi:search-test-" + std::to_string(getpid());
  bool ownsIndex = fs_create_index(fixtureStat.st_dev, index.c_str(), B_STRING_TYPE, 0) == 0;
  check(ownsIndex, "create isolated owned BFS test index");
  BNode typed((root + "/same.txt").c_str()); BString attribute("native-search-attribute");
  check(typed.WriteAttrString(index.c_str(), &attribute) == B_OK, "synthetic indexed attribute written");
  request.expression = index + "==\"native-search-attribute\"";
  result = run(); check(result.error.empty() && result.matched == 1, "native indexed attribute query returns original");
  typed.RemoveAttr(index.c_str());
  check(ownsIndex && fs_remove_index(fixtureStat.st_dev, index.c_str()) == 0, "only owned test index removed");
  request.expression = "((invalid";
  check(!run().error.empty(), "invalid BFS syntax reported, not empty success");
  request.expression = "name==\"listi-no-match-18972\"";
  result = run(); check(result.error.empty() && result.matched == 0, "empty BFS result completes normally");
  struct stat st; stat(root.c_str(), &st); BVolume volume(st.st_dev); BPath trash;
  if (find_directory(B_TRASH_DIRECTORY, &trash, true, &volume) != B_OK) return 3;
  std::string trashed = std::string(trash.Path()) + "/listi-search-owned-" + std::to_string(getpid());
  file(trashed); request.root = trash.Path(); request.expression = "listi-search-owned-"; request.predicate = false;
  check(!run().error.empty(), "search inside Trash requires explicit inclusion");
  request.includeTrash = true; result = run();
  check(result.error.empty() && result.matched == 1, "explicit Trash scope finds owned fixture");
  request.predicate = true; request.expression = "name==\"listi-search-owned-" + std::to_string(getpid()) + "\"";
  check(run().matched == 1, "BFS query includes Trash when requested");
  request.root = "/boot"; request.includeTrash = false;
  check(run().matched == 0, "BFS query excludes Trash by default");
  unlink(trashed.c_str());
  SearchRequest recent;
  recent.root = root;
  recent.flat = recent.recentlyModified = true;
  const std::string config = root + "/config";
  const std::string recentRoot = root + "/recent-root";
  const std::string recentNested = root + "/nested/recent-nested";
  mkdir(config.c_str(), 0700);
  file(config + "/hidden");
  file(recentRoot);
  file(recentNested);
  symlink(recentRoot.c_str(), (root + "/recent-link").c_str());
  const time_t now = time(nullptr);
  auto stamp = [&](const std::string &path, time_t seconds, long nanos = 0) {
    const struct timespec times[] = {{0, UTIME_OMIT}, {seconds, nanos}};
    return utimensat(AT_FDCWD, path.c_str(), times, 0) == 0;
  };
  check(stamp(root + "/same.txt", now - 9 * 86400) &&
            stamp(recentRoot, now - 8, 400) && stamp(recentNested, now - 8, 600),
        "set old and subsecond modification times");
  std::vector<SearchHit> recentHits;
  auto snapshot = [&] {
    recentHits.clear();
    return SearchFiles(recent, [] { return true; }, [&](const SearchHit &hit) {
      recentHits.push_back(hit);
      return true;
    });
  };
  auto snapshotResult = snapshot();
  const auto findRecent = [&](const std::string &path) {
    return std::find_if(recentHits.begin(), recentHits.end(),
                        [&](const auto &hit) { return hit.path == path; });
  };
  const auto firstNested = findRecent(recentNested), firstRoot = findRecent(recentRoot);
  check(snapshotResult.error.empty() && !snapshotResult.skipped &&
            firstNested < firstRoot && firstRoot != recentHits.end() &&
            firstNested->relativeFolder == root + "/nested" &&
            firstRoot->relativeFolder == root && SameSearchEntry(*firstNested),
        "recent snapshot has full original folders and descending subsecond timestamps");
  check(findRecent(root + "/same.txt") == recentHits.end() &&
            findRecent(config + "/hidden") == recentHits.end() &&
            findRecent(root + "/recent-link") == recentHits.end() &&
            findRecent(root + "/linked directory/same.txt") == recentHits.end(),
        "recent snapshot excludes old files, config and file or folder symlinks");
  check(snapshotResult.recentIndex && snapshotResult.volumeVisited > 0,
        "recent snapshot uses the real BFS modification-time index");
  std::vector<std::string> indexedPaths;
  for (const auto &hit : recentHits)
    indexedPaths.push_back(hit.path);
  recent.volumeVisitLimit = 1;
  snapshotResult = snapshot();
  std::vector<std::string> walkedPaths;
  for (const auto &hit : recentHits)
    walkedPaths.push_back(hit.path);
  check(!snapshotResult.recentIndex && snapshotResult.volumeVisited == 1 &&
            !snapshotResult.limited && !snapshotResult.skipped && walkedPaths == indexedPaths,
        "capped BFS query falls back to a complete home walk with the same ordered paths");
  recent.volumeVisitLimit = 1000000;
  const auto expectedNewest = recentHits.empty() ? std::string() : recentHits.front().path;
  recent.resultLimit = 1;
  snapshotResult = snapshot();
  check(snapshotResult.capped && !snapshotResult.limited && recentHits.size() == 1 &&
            recentHits.front().path == expectedNewest,
        "recent snapshot result cap retains the actual newest hit");
  recent.resultLimit = 5000;
  check(stamp(root + "/same.txt", now - 1), "modify an old file outside the search");
  snapshotResult = snapshot();
  check(!snapshotResult.capped && findRecent(root + "/same.txt") != recentHits.end() &&
            findRecent(root + "/nested/same.txt") != recentHits.end(),
        "fresh snapshot finds external edits and keeps separate duplicate names");
  recent.volumeVisitLimit = 1;
  recent.visitLimit = 1;
  check(snapshot().limited, "recent snapshot flags an incomplete visit limit");
  recent.visitLimit = 250000;
  recent.root = trash.Path();
  recent.includeTrash = true;
  check(!snapshot().error.empty() && recentHits.empty(),
        "recent snapshot cannot scan Trash even with includeTrash set");
  unlink(recentRoot.c_str());
  unlink(recentNested.c_str());
  unlink((root + "/recent-link").c_str());
  unlink((config + "/hidden").c_str());
  rmdir(config.c_str());

  InterruptedVolumes().Block(root + "/nested");
  request.root = root; request.predicate = false; request.expression = "same";
  result = run();
  check(result.error.empty() && result.matched == 1 && result.skipped == 1 &&
            hits.front().path == root + "/same.txt",
        "recursive search reports an unavailable branch without losing healthy results");
  request.predicate = true; request.expression = "name==\"same.txt\"";
  result = run();
  check(result.error.empty() && result.matched == 1 && result.skipped == 1 &&
            hits.front().path == root + "/same.txt",
        "BFS search reports in-scope matches omitted on an unavailable branch");
  for (const char *path : {"same.txt", "nested/same.txt", "literal[1].txt", "Å space.txt", "linked directory", "broken link"}) unlink((root + "/" + path).c_str());
  rmdir((root + "/nested").c_str()); rmdir(root.c_str());
  unlink((sibling + "/same.txt").c_str()); rmdir(sibling.c_str());
  std::cout << checks << " checks, " << failed << " failures\n";
  return failed ? 1 : 0;
}
