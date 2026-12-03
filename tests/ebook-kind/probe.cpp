// SPDX-License-Identifier: MIT
#include "EpubIdentity.h"
#include <iostream>
#include <filesystem>
#include <stdexcept>
#include <sys/stat.h>

int main(int argc, char **argv) {
  if (argc < 3) return 2;
  if (std::string(argv[1]) == "replacement") {
    if (argc != 4) return 2;
    struct stat shown{};
    if (lstat(argv[2], &shown) != 0) return 2;
    std::filesystem::rename(argv[3], argv[2]);
    try {
      if (Listi::IsLocalEpub(argv[2], shown)) {
        std::cerr << "Replacement accepted for the original identity\n";
        return 1;
      }
    } catch (const std::runtime_error &) {
      // Refusing an outdated input is also a valid classifier outcome.
    }
    return 0;
  }
  for (int i = 2; i < argc; ++i) {
    struct stat expected{};
    if (lstat(argv[i], &expected) != 0) return 2;
    if (Listi::IsLocalEpub(argv[i], expected) != (std::string(argv[1]) == "book")) {
      std::cerr << "Unexpected EPUB classification: " << argv[i] << '\n';
      return 1;
    }
  }
}
