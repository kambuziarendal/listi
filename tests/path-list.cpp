// SPDX-License-Identifier: MIT
#include "PathList.h"
#include <cassert>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <unistd.h>

int main() {
  char fixture[] = "/tmp/listi-paths-XXXXXX";
  assert(mkdtemp(fixture));
  namespace fs = std::filesystem;
  const auto root = fs::canonical(fixture);
  const auto folder = root / "work", list = root / "list";
  fs::create_directory(folder);
  std::ofstream(folder / "ordinary") << "original";
  std::ofstream(folder / "line\nbreak") << "line";
  const char data[] = "./ordinary\0line\nbreak\0missing\0";
  std::ofstream(list, std::ios::binary).write(data, sizeof(data) - 1);
  struct stat st;
  assert(lstat(list.c_str(), &st) == 0);
  Listi::SearchHit file{list.string(), int64_t(st.st_dev), int64_t(st.st_ino)};
  auto read = [&](Listi::PathListFormat format = Listi::PathListFormat::Nul) {
    return Listi::ReadPathList(file, folder.string(), format, [] { return false; });
  };
  auto first = read();
  assert(first.incomplete.empty() && first.hits.size() == 2 && first.problems.size() == 1);
  assert(first.hits[0].path == folder / "ordinary" && first.hits[1].path == folder / "line\nbreak");
  assert(first.problems[0] == "Missing: " + (folder / "missing").string());
  assert(Listi::DisplayPathBytes("line\nbreak") == "line\\nbreak");
  fs::resize_file(list, sizeof(data) - 2);
  auto truncated = read();
  assert(!truncated.incomplete.empty() && truncated.hits.size() == 2 && truncated.problems.empty());
  const std::string literal = "  \"quoted\" '$HOME' *; $(echo nope)  ";
  std::ofstream(folder / literal) << "literal";
  std::ofstream(folder / "with CR\r") << "carriage return";
  const std::string lines = literal + "\n./ordinary\nmissing\nwith CR\r\n";
  std::ofstream(list, std::ios::binary) << lines;
  const auto lf = Listi::PathListFormat::Lines;
  auto parsed = read(lf);
  assert(parsed.incomplete.empty() && parsed.hits.size() == 3 && parsed.problems == first.problems);
  assert(parsed.hits[0].path == folder / literal && parsed.hits[1].path == folder / "ordinary");
  assert(parsed.hits[2].path == folder / "with CR\r");
  fs::resize_file(list, lines.size() - 1);
  parsed = read(lf);
  assert(parsed.incomplete.find("no LF") != std::string::npos && parsed.hits.size() == 2);
  const char invalid[] = "ordinary\nordinary\0suffix\n";
  std::ofstream(list, std::ios::binary).write(invalid, sizeof(invalid) - 1);
  parsed = read(lf);
  assert(parsed.incomplete.find("NUL byte") != std::string::npos && parsed.hits.size() == 1);
  std::cout << "LF: literal names, record order, missing entry, CR, missing final LF and embedded NUL passed\n";
  fs::rename(list, root / "previous");
  std::ofstream(list) << "replacement";
  assert(!read().incomplete.empty() && read().hits.empty());
  fs::remove_all(root);
  std::cout << "Complete and truncated NUL input, explicit folder, newline, missing and replaced list: passed\n";
}
