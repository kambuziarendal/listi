// SPDX-License-Identifier: MIT
#include "FileRevisionKey.h"
#include "TextConvert.h"
#include <cassert>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <unistd.h>

namespace {
using namespace Listi;
void Put(const std::string &path, const std::string &bytes) {
  std::ofstream(path, std::ios::binary) << bytes;
}
std::string Get(const std::string &path) {
  std::ifstream input(path, std::ios::binary);
  assert(input);
  return {std::istreambuf_iterator<char>(input), {}};
}
struct Scratch {
  char path[64] = "/tmp/listi-text-convert-XXXXXX";
  Scratch() { assert(mkdtemp(path)); }
  ~Scratch() { std::filesystem::remove_all(path); }
};
Job Plan(const std::string &folder, int format, const std::vector<std::string> &files) {
  Job job{Action::ConvertText, files, folder};
  job.textOption = format;
  struct stat st;
  assert(!stat(folder.c_str(), &st));
  job.expectedDestination = {int32_t(st.st_dev), int64_t(st.st_ino)};
  for (const auto &file : files) {
    assert(!lstat(file.c_str(), &st));
    job.expectedSources[file] = {int32_t(st.st_dev), int64_t(st.st_ino)};
    job.textRevisions[file] = FileRevisionKey(st);
  }
  return job;
}
}

int main() {
  using namespace Listi;
  Scratch area;
  const std::string src = Join(area.path, "orig");
  const auto utf = src + ".utf8-lf.txt";
  const std::string prefix(300000, 'a');
  const std::string original = prefix + "\x80\r\n\r\n\x93" "fin" "\x94";
  Put(src, original);
  auto forward = Plan(area.path, 0, {src});
  assert(RunTextConversion(forward, {}).completed == 1);
  assert(Get(utf) == prefix + "€\n\n“fin”" && Get(src) == original);
  assert(RunTextConversion(Plan(area.path, 7, {utf}), {}).completed == 1);
  assert(Get(utf + ".cp1252-crlf.txt") == original);

  const auto bad = Join(area.path, "bad"), good = Join(area.path, "good");
  Put(bad, prefix + "🙂");
  Put(good, "w\r\n\n\rX\n");
  auto mixed = RunTextConversion(Plan(area.path, 7, {bad, good}), {});
  assert(mixed.completed == 1 && mixed.errors.size() == 1);
  assert(mixed.outcomes[0].status == "failed" && mixed.outcomes[1].status == "converted");
  assert(!std::filesystem::exists(bad + ".cp1252-crlf.txt"));
  assert(Get(good + ".cp1252-crlf.txt") == "w\r\n\r\n\r\nX\r\n");

  Put(utf, "occupied");
  assert(RunTextConversion(forward, {}).completed == 0 && Get(utf) == "occupied");
  std::filesystem::remove(utf);
  // A late cancellation after output creation removes only the new incomplete file.
  bool proceed = true;
  Hooks stop;
  stop.proceed = [&] { return proceed; };
  stop.progress = [&](const std::string &, uint64_t) { proceed = false; };
  auto cancelled = RunTextConversion(forward, stop);
  assert(cancelled.cancelled && !cancelled.completed && !std::filesystem::exists(utf));
  Put(src, "different revision");
  assert(!RunTextConversion(forward, {}).completed && !std::filesystem::exists(utf));
  Put(src, "");
  assert(RunTextConversion(Plan(area.path, 0, {src}), {}).completed == 1 && Get(utf).empty());
  for (const std::string malformed : {"\xc0\xaf", "\xe0\x80\x80", "\xed\xa0\x80", "\xf4\x90\x80\x80", "\xf0\x9f"}) {
    Put(bad, malformed);
    assert(!RunTextConversion(Plan(area.path, 7, {bad}), {}).completed);
  }
  Put(bad, "\x81");
  assert(!RunTextConversion(Plan(area.path, 0, {bad}), {}).completed);
  Put(bad, std::string("x\0y", 3));
  assert(!RunTextConversion(Plan(area.path, 0, {bad}), {}).completed);
  Put(bad, "\xef\xbb\xbf" "café");
  assert(RunTextConversion(Plan(area.path, 7, {bad}), {}).completed == 1);
  assert(Get(bad + ".cp1252-crlf.txt") == "caf\xe9");
}
