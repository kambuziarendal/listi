// SPDX-License-Identifier: MIT
#include "EpubIdentity.h"
#include "DocxExcerpt.h"
#include "PptxExcerpt.h"
#include "XlsxExcerpt.h"
#include <cassert>
#include <cstring>
#include <exception>
#include <fcntl.h>
#include <unistd.h>

static bool missing = false;
static int blocked = 0;
extern "C" void *__real_dlopen(const char *, int);
extern "C" void *__wrap_dlopen(const char *name, int flags) {
  if (missing && name && !strncmp(name, "libexpat.so", 11)) {
    ++blocked;
    return nullptr;
  }
  return __real_dlopen(name, flags);
}

int main(int argc, char **argv) {
  using namespace Listi;
  struct stat st{};
  assert(argc == 2 && !lstat(argv[1], &st));
  assert(IsLocalEpub(argv[1], st));
  missing = true;
  assert(!IsLocalEpub(argv[1], st) && blocked == 2);
  // An EPUB is a bounded ZIP. Each Office reader must report the missing
  // dependency before it can inspect the format-specific parts.
  int fd = open(argv[1], O_RDONLY);
  assert(fd >= 0);
  auto verify = [&](auto read) {
    const int before = blocked;
    try {
      read();
      assert(false);
    } catch (const std::exception &e) {
      assert(strstr(e.what(), "XML library missing") && blocked == before + 2);
    }
  };
  bool truncated = false;
  auto proceed = [] { return true; };
  verify([&] { ReadDocxExcerpt(fd, st.st_size, proceed, truncated); });
  verify([&] { ReadXlsxExcerpt(fd, st.st_size, proceed, truncated); });
  verify([&] { ReadPptxSlide(fd, st.st_size, 1, proceed); });
  close(fd);
}
