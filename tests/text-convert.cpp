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
void CheckUtf16(const std::string &folder) {
  using namespace std::string_literals;
  const auto source = Join(folder, "unicode");
  const auto le = source + ".utf16le-lf.txt";
  const auto be = source + ".utf16be-lf.txt";
  const auto utf8 = source + ".utf8-lf.txt";
  const auto leBom = "\xff\xfe"s, beBom = "\xfe\xff"s;
  const auto utf8Bom = "\xef\xbb\xbf"s;
  const auto text = "é🙂\n\nX"s;
  const auto leText = "\xe9\x00\x3d\xd8\x42\xde\x0a\x00\x0a\x00\x58\x00"s;
  const auto beText = "\x00\xe9\xd8\x3d\xde\x42\x00\x0a\x00\x0a\x00\x58"s;

  // Two leading U+FEFFs mean a signature followed by an actual character.
  const auto original = utf8Bom + utf8Bom + "é🙂\r\n\rX";
  Put(source, original);
  const auto toLE = Plan(folder, 10, {source}), toBE = Plan(folder, 11, {source});
  assert(RunTextConversion(toLE, {}).completed == 1 && Get(le) == leBom + leBom + leText);
  assert(RunTextConversion(toBE, {}).completed == 1 && Get(be) == beBom + beBom + beText);
  assert(Get(source) == original);
  assert(!RunTextConversion(toLE, {}).completed && Get(le) == leBom + leBom + leText);
  assert(RunTextConversion(Plan(folder, 8, {le}), {}).completed == 1);
  assert(RunTextConversion(Plan(folder, 9, {be}), {}).completed == 1);
  assert(Get(le + ".utf8-lf.txt") == utf8Bom + text);
  assert(Get(be + ".utf8-lf.txt") == utf8Bom + text);

  Put(source, leText);
  assert(RunTextConversion(Plan(folder, 8, {source}), {}).completed == 1);
  assert(Get(utf8) == text && Get(source) == leText);
  std::filesystem::remove(utf8);
  Put(source, beText);
  assert(RunTextConversion(Plan(folder, 9, {source}), {}).completed == 1);
  assert(Get(utf8) == text && Get(source) == beText);
  std::filesystem::remove(utf8);

  Put(source, "x\r\ny\r");
  assert(RunTextConversion(Plan(folder, 15, {source}), {}).completed == 1);
  const auto beCRLF = source + ".utf16be-crlf.txt";
  assert(Get(beCRLF) == beBom + "\x00\x78\x00\x0d\x00\x0a\x00\x79\x00\x0d\x00\x0a"s);
  assert(RunTextConversion(Plan(folder, 13, {beCRLF}), {}).completed == 1);
  assert(Get(beCRLF + ".utf8-crlf.txt") == "x\r\ny\r\n");

  for (const auto &malformed : {beBom + beText, leText + "\x01"s, leText + "\x00\xd8"s,
       leText + "\x00\xdc"s, leText + "\x00\xd8\x41\x00"s, leText + "\x00\x00"s}) {
    Put(source, malformed);
    const auto rejected = RunTextConversion(Plan(folder, 8, {source}), {});
    assert(!rejected.completed && rejected.outcomes[0].status == "failed");
    assert(!std::filesystem::exists(utf8) && Get(source) == malformed);
  }
  Put(source, leBom + leText);
  assert(!RunTextConversion(Plan(folder, 9, {source}), {}).completed);
  assert(!std::filesystem::exists(utf8));
  std::filesystem::remove(le);
  Put(source, "\xf0\x9f"s);
  assert(!RunTextConversion(Plan(folder, 10, {source}), {}).completed);
  assert(!std::filesystem::exists(le));

  // A revision change during the write pass must not leave an output.
  Put(source, std::string(32768, 'x') + "🙂");
  auto stale = Plan(folder, 10, {source});
  Hooks mutate;
  mutate.progress = [&](const std::string &, uint64_t) { Put(source, "new revision"); };
  assert(!RunTextConversion(stale, mutate).completed);
  assert(!std::filesystem::exists(le) && Get(source) == "new revision");
  assert(!RunTextConversion(stale, {}).completed);

  Put(source, "");
  assert(RunTextConversion(Plan(folder, 10, {source}), {}).completed == 1 && Get(le) == leBom);
  assert(RunTextConversion(Plan(folder, 8, {le}), {}).completed == 0); // Occupied UTF-8 output.
  std::filesystem::remove(le + ".utf8-lf.txt");
  assert(RunTextConversion(Plan(folder, 8, {le}), {}).completed == 1);
  assert(Get(le + ".utf8-lf.txt").empty());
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
  CheckUtf16(area.path);
}
