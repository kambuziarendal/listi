// SPDX-License-Identifier: MIT
#include "OdtBodySearch.h"
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#include <iostream>

int main(int argc, char **argv) {
  if (argc != 4) return 2;
  int fd = open(argv[1], O_RDONLY);
  struct stat st{};
  if (fd < 0 || fstat(fd, &st)) return 2;
  bool foundInParagraph = false;
  const auto result = Listi::SearchOdtBody(fd, st.st_size, argv[2], [] { return true; },
      [&](std::string_view paragraph) { foundInParagraph |= paragraph.find(argv[2]) != paragraph.npos; });
  if ((result == Listi::OdtMatch::Yes && !foundInParagraph) ||
      (result == Listi::OdtMatch::No && foundInParagraph)) return 1;
  close(fd);
  using Listi::OdtMatch;
  const char *observed = result == OdtMatch::Yes ? "match" : result == OdtMatch::No ? "miss" : "unreadable";
  std::cout << argv[2] << ": " << observed << '\n';
  return std::string_view(observed) == argv[3] ? 0 : 1;
}
