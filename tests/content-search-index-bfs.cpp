// SPDX-License-Identifier: MIT
#include "FileSearch.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <fs_info.h>
#include <iostream>
#include <vector>
#include <sys/stat.h>
#include <unistd.h>

namespace {
std::string cachePath;
bool sameTime(timespec a, timespec b) {
  return a.tv_sec == b.tv_sec && a.tv_nsec == b.tv_nsec;
}

void record(const char* label, const struct stat& st) {
  printf("%s dev=%lld inode=%lld size=%lld mtime=%lld.%09ld ctime=%lld.%09ld\n",
      label, (long long)st.st_dev, (long long)st.st_ino, (long long)st.st_size,
      (long long)st.st_mtim.tv_sec, st.st_mtim.tv_nsec,
      (long long)st.st_ctim.tv_sec, st.st_ctim.tv_nsec);
}
}

// Only redirect the cache location. Each SearchFiles opens its own on-disk index.
extern "C" std::string __wrap__ZN5Listi18ContentSearchIndex11DefaultPathEv() {
  return cachePath;
}

int main() {
  char directory[] = "/tmp/Listi-bfs-search-XXXXXX", canonical[PATH_MAX];
  if (!mkdtemp(directory) || !realpath(directory, canonical)) return 2;
  const std::string root = std::string(canonical) + "/scope", file = root + "/note.txt";
  cachePath = std::string(canonical) + "/cache";
  if (mkdir(root.c_str(), 0700)) return 2;
  int fd = open(file.c_str(), O_CREAT | O_EXCL | O_RDWR, 0600);
  struct stat before{}, after{};
  fs_info fs{};
  if (fd < 0 || write(fd, "empty", 5) != 5 || fsync(fd) || fstat(fd, &before) ||
      fs_stat_dev(before.st_dev, &fs) || strcmp(fs.fsh_name, "bfs")) return 2;
  printf("filesystem=%s\n", fs.fsh_name);
  record("before", before);
  auto search = [&](const char* label, bool indexed, size_t hits, size_t ruled, size_t built) {
    Listi::SearchRequest request{root, "token"};
    request.content = true;
    request.contentIndex = indexed;
    std::vector<std::string> paths;
    const auto result = Listi::SearchFiles(request, [] { return true; },
        [&](const Listi::SearchHit& hit) { paths.push_back(hit.path); return true; });
    std::cout << label << " matched=" << result.matched << " indexRuledOut=" << result.indexRuledOut
              << " indexBuilt=" << result.indexBuilt << " skipped=" << result.skipped << std::endl;
    return result.error.empty() && !result.skipped && !result.limited && !result.cancelled &&
        result.matched == hits && paths.size() == hits && (!hits || paths.front() == file) &&
        result.indexRuledOut == ruled && result.indexBuilt == built;
  };
  if (!search("cold", true, 0, 0, 1) || !search("warm", true, 0, 1, 0)) return 2;
  timespec restore[] = {before.st_atim, before.st_mtim};
  if (pwrite(fd, "token", 5, 0) != 5 || fsync(fd) || futimens(fd, restore) ||
      close(fd) || stat(file.c_str(), &after)) return 2;
  record("after", after);
  if (before.st_dev != after.st_dev || before.st_ino != after.st_ino ||
      before.st_size != after.st_size || !sameTime(before.st_mtim, after.st_mtim)) return 2;
  const bool direct = search("uncached after edit", false, 1, 0, 0);
  const bool cached = search("indexed after edit", true, 1, 0, 1);
  unlink(file.c_str()); unlink(cachePath.c_str()); rmdir(root.c_str()); rmdir(canonical);
  return direct && cached ? 0 : 1;
}
