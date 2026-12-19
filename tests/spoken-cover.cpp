// SPDX-License-Identifier: MIT
#include "SpokenCover.h"
#include <cassert>
#include <cstdio>
namespace ListiMedia { int CoverPriority(const char*); }
int main() {
  struct stat file{};
  file.st_mode=S_IFREG;
  file.st_dev=17;
  file.st_size=128;
  auto rank=[&](const char* name) {
    return Listi::SpokenCoverRank(name,"episode",ListiMedia::CoverPriority(name),file,17);
  };
  assert(rank("COVER.JPG")<rank("folder.png"));
  assert(rank("front.jpg")<rank("episode.JPEG"));
  assert(rank("episode.JPEG")<rank("art.png") && rank("art.png")<99);
  assert(rank(".hidden.jpg")==99 && rank("cover.jpg.tmp")==99 && rank("track.mp3")==99);
  file.st_mode=S_IFLNK;
  assert(rank("cover.jpg")==99);
  file.st_mode=S_IFDIR;
  assert(rank("cover.jpg")==99);
  file.st_mode=S_IFREG;
  file.st_dev=18;
  assert(rank("cover.jpg")==99);
  file.st_dev=17;
  file.st_size=0;
  assert(rank("cover.jpg")==99);
  puts("PASS local cover precedence, extensions, hidden, symlink, directory, other device and empty input");
}
