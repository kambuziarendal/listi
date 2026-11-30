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
  rows = VerifyChecksumManifest(manifest, race);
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
  fs::remove_all(dir);
  puts("Manifest core: escaped name, empty input, matches, occupied output, truncation, unsafe path, late file changes, cancel and FIFO OK");
}
