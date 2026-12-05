// SPDX-License-Identifier: MIT
#include "XlsxExcerpt.h"
#include <fcntl.h>
#include <iostream>
#include <sys/stat.h>
#include <unistd.h>

int main(int argc, char **argv) {
  if (argc != 2) return 1;
  int fd = open(argv[1], O_RDONLY);
  struct stat st{};
  if (fd < 0 || fstat(fd, &st)) return 1;
  bool truncated = false;
  try {
    std::cout << Listi::ReadXlsxExcerpt(fd, st.st_size, [] { return true; }, truncated);
  } catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 2;
  }
  close(fd);
  return truncated ? 3 : 0;
}
