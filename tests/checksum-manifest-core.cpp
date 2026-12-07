// SPDX-License-Identifier: MIT
#include "ChecksumManifest.h"
#include <cassert>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <unistd.h>

namespace fs = std::filesystem;
using namespace Listi;

static void Put(const std::string &path, const std::string &bytes) {
  std::ofstream output(path, std::ios::binary);
  assert(output.write(bytes.data(), bytes.size()));
}

static std::string Get(const std::string &path) {
  std::ifstream input(path, std::ios::binary);
  assert(input);
  return {std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
}

template<class Fn> static void Rejected(Fn fn) {
  try { fn(); }
  catch (const std::runtime_error &) { return; }
  assert(false && "Expected failure");
}

static void CheckSfv(const fs::path &dir) {
  const std::string sfv = (dir / "selection.sfv").string();
  const std::string digits = (dir / "nine digits").string();
  fs::create_directory(dir / "sub");
  const std::string empty = (dir / "sub/empty").string();
  Put(digits, "123456789");
  Put(empty, "");
  const auto create = [&](const std::vector<std::string> &sources) {
    CreateChecksumManifest(sfv, sources, {}, {}, {}, ChecksumFormat::Sfv);
  };
  const auto verify = [&] { return VerifyChecksumManifest(sfv, {}, {}, ChecksumFormat::Sfv); };
  for (const char *name : {"line\nbreak", "a\\b", " space", "space ", "a:b"}) {
    const auto bad = dir / name;
    Put(bad.string(), "test");
    Rejected([&] { create({digits, bad.string()}); });
    assert(!fs::exists(sfv));
  }
  const auto semicolon = (dir / ";comment").string();
  Put(semicolon, "123456789");
  create({semicolon});
  assert(Get(sfv) == "; Listi SFV v1: 1\n./;comment CBF43926\n");
  const auto escaped = verify();
  assert(escaped.size() == 1 && escaped[0].name == ";comment" &&
         escaped[0].status == ChecksumStatus::Match);
  assert(fs::remove(sfv));
  create({digits, empty});
  const auto emitted = Get(sfv);
  assert(emitted == "; Listi SFV v1: 2\nnine digits CBF43926\nsub/empty 00000000\n");
  Rejected([&] { create({empty}); });
  assert(Get(sfv) == emitted);
  Put(sfv, emitted.substr(0, emitted.find("sub/empty")));
  Rejected(verify);

  const std::string external = "\xef\xbb\xbf; external comment\r\n\r\n"
      "nine digits cbf43926\r\n; another comment\r\nsub\\empty\t00000000";
  Put(sfv, external);
  auto rows = verify();
  assert(rows.size() == 2 && rows[0].name == "nine digits" && rows[1].name == "sub/empty");
  for (const auto &row : rows) assert(row.status == ChecksumStatus::Match);
  Put(digits, "modified");
  assert(fs::remove(empty));
  rows = verify();
  assert(rows[0].status == ChecksumStatus::Changed && rows[1].status == ChecksumStatus::Missing);
  assert(Get(sfv) == external);
  assert(symlink(digits.c_str(), empty.c_str()) == 0);
  rows = verify();
  assert(rows[1].status == ChecksumStatus::Unreadable);

  for (const char *bad : {"../nine digits DEADBEEF", "..\\nine digits DEADBEEF",
                          "/absolute 12345678", "C:\\outside 12345678", "\\\\host\\share 12345678",
                          "bad 1234567G", "bad 1234567", "bad  12345678",
                          "sub/empty 00000000\nsub\\empty 00000000", "; comments only\n"}) {
    Put(sfv, bad);
    Rejected(verify);
  }
  puts("SFV: CRC-32 known and empty vectors, CRLF/comments, relative Windows paths, missing final newline, statuses, unsafe/ambiguous names and no replacement OK");
}

int main() {
  char tmp[] = "/tmp/listi-manifest-core-XXXXXX";
  assert(mkdtemp(tmp));
  const auto dir = fs::canonical(tmp);
  const std::string odd = (dir / "line\nbreak\\and space").string();
  const std::string big = (dir / "large").string(), empty = (dir / "empty").string();
  const std::string manifest = (dir / "selection.sha256").string();
  Put(odd, "original"); Put(big, std::string(150000, 'c')); Put(empty, "");
  const std::vector<std::string> selection{odd, empty, big};
  CreateChecksumManifest(manifest, selection);
  auto rows = VerifyChecksumManifest(manifest);
  assert(rows.size() == 3 && rows[0].name == fs::path(odd).filename().string());
  for (const auto &row : rows) assert(row.status == ChecksumStatus::Match);
  const auto originalManifest = Get(manifest);
  assert(originalManifest.find("\\n") != std::string::npos);

  Rejected([&] { CreateChecksumManifest(manifest, selection); });
  assert(Get(manifest) == originalManifest);
  Put(manifest, originalManifest.substr(0, originalManifest.rfind('\n', originalManifest.size()-2)+1));
  Rejected([&] { VerifyChecksumManifest(manifest); });
  Put(manifest, originalManifest.substr(0, originalManifest.size() - 1));
  Rejected([&] { VerifyChecksumManifest(manifest); });
  Put(manifest, std::string(64, '0') + "  ../escaped\n");
  Rejected([&] { VerifyChecksumManifest(manifest); });
  Put(manifest, originalManifest);

  TransferControl race;
  race.progress = [&](uint64_t bytes) {
    if (bytes == 65536 && fs::exists(empty)) {
      Put(odd, "changed after hash");
      assert(unlink(empty.c_str()) == 0);
    }
  };
  ContentCoverage coverage;
  rows = VerifyChecksumManifest(manifest, race, {}, ChecksumFormat::Sha256, &coverage);
  assert(coverage.found == 1 && coverage.requested == 3);
  assert(rows[0].status == ChecksumStatus::Unreadable && rows[1].status == ChecksumStatus::Missing &&
         rows[2].status == ChecksumStatus::Match);
  assert(Get(manifest) == originalManifest);

  Put(empty, "");
  bool proceed = true;
  TransferControl cancel;
  cancel.progress = [&](uint64_t) { proceed = false; };
  cancel.proceed = [&] { return proceed; };
  const std::string aborted = (dir / "aborted.sha256").string();
  try { CreateChecksumManifest(aborted, selection, {}, cancel); assert(false); }
  catch (const Cancelled &) {}
  assert(!fs::exists(aborted));
  assert(mkfifo(aborted.c_str(), 0600) == 0);
  Rejected([&] { VerifyChecksumManifest(aborted); });
  assert(fs::is_fifo(aborted));
  CheckSfv(dir);
  fs::remove_all(dir);
  puts("Manifest core: escaped name, empty input, matches, occupied output, truncation, unsafe path, late file changes, cancel and FIFO OK");
}
