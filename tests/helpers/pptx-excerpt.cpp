// SPDX-License-Identifier: MIT
#include "PptxExcerpt.h"
#include <cstdlib>
#include <fcntl.h>
#include <iostream>
#include <sys/stat.h>
#include <unistd.h>

int main(int argc, char **argv) {
  if (argc != 3) return 1;
  int fd = open(argv[1], O_RDONLY);
  struct stat st{};
  if (fd < 0 || fstat(fd, &st)) return 1;
  try {
    auto slide = Listi::ReadPptxSlide(fd, st.st_size, std::atoi(argv[2]), [] { return true; });
    close(fd);
    std::cout << slide.count << '\n' << slide.text;
    return slide.truncated ? 3 : 0;
  } catch (const std::exception &error) {
    close(fd);
    std::cerr << error.what() << '\n';
    return 2;
  }
}
