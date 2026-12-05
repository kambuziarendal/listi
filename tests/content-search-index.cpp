// SPDX-License-Identifier: MIT
#include "ContentSearchIndex.h"
#include <cstdlib>
#include <fcntl.h>
#include <iostream>
#include <unistd.h>
using Listi::ContentSearchIndex;

int main() {
  char directory[] = "/tmp/listi-content-index-XXXXXX";
  if (!mkdtemp(directory)) return 1;
  const std::string path = std::string(directory) + "/index";
  struct stat st{};
  st.st_mode = S_IFREG | 0600;
  st.st_size = 30;
  st.st_mtim.tv_nsec = 1;
  const auto revision = ContentSearchIndex::Revision("sample", st);
  const std::string text = "text one two three";
  using Lookup = ContentSearchIndex::Lookup;
  bool passed = true;
  auto check = [&](bool result, const char *label) {
    passed &= result;
    std::cout << (result ? "PASS " : "FAIL ") << label << std::endl;
  };
  {
    ContentSearchIndex index(path);
    check(index.Put(revision, ContentSearchIndex::Summarize(text)), "store a file signature");
  }
  struct stat rawSlot;
  if (stat(path.c_str(), &rawSlot)) return 1;
  {
    ContentSearchIndex index(path);
    check(index.Check(revision, "two thr") == Lookup::Possible, "reopened signature admits new matching phrase");
    check(index.Check(revision, "absent") == Lookup::Absent, "reopened signature rules out nonmatch");
    check(index.Check(revision, "xx") == Lookup::Unknown, "short literal requires scanning");
    auto bodyKey = [&]() {
      return ContentSearchIndex::Revision("sample", st, ContentSearchIndex::Representation::OdtParagraphs);
    };
    check(index.Check(bodyKey(), "body token") == Lookup::Unknown,
          "legacy raw negative cannot reject an ODT body");
    ContentSearchIndex::Signature paragraphs{};
    ContentSearchIndex::Include(paragraphs, "body token");
    ContentSearchIndex::Include(paragraphs, "final paragraph");
    check(index.Put(bodyKey(), paragraphs), "store decoded paragraph signature");
    check(index.Check(bodyKey(), "body token") == Lookup::Possible &&
          index.Check(bodyKey(), "paragraph") == Lookup::Possible &&
          index.Check(bodyKey(), "absent") == Lookup::Absent, "all decoded paragraphs contribute");
    ++st.st_ctim.tv_nsec;
    check(index.Check(bodyKey(), "absent") == Lookup::Unknown, "edited ODT ignores old negative");
    check(index.Check(ContentSearchIndex::Revision("sample", st), "absent") == Lookup::Unknown,
          "same-length changed file cannot inherit negative result");
  }
  struct stat stored;
  if (stat(path.c_str(), &stored)) return 1;
  check((stored.st_mode & 0777) == 0600, "private cache");
  // Truncate inside the original raw record, leaving the header intact.
  if (truncate(path.c_str(), rawSlot.st_size - 1)) return 1;
  {
    ContentSearchIndex damaged(path);
    check(damaged.Check(revision, "absent") == Lookup::Unknown, "torn slot falls back to scanning");
  }
  unlink(path.c_str());
  rmdir(directory);
  return passed ? 0 : 1;
}
