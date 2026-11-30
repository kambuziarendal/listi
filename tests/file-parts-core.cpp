// SPDX-License-Identifier: MIT
#include "FileParts.h"
#include <cassert>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <sys/wait.h>
#include <unistd.h>

namespace fs = std::filesystem;
using namespace Listi;

static void Write(const std::string &path, const std::string &bytes) {
  assert(std::ofstream(path, std::ios::binary).write(bytes.data(), bytes.size()));
}
static std::string Read(const std::string &path) {
  std::ifstream stream(path, std::ios::binary);
  assert(stream);
  return {std::istreambuf_iterator<char>(stream), {}};
}
template<class Action> static void Reject(Action action) {
  try { action(); }
  catch (const std::runtime_error &) { return; }
  assert(false && "Expected refusal");
}
int main() {
  char tmp[] = "/tmp/listi-file-parts-XXXXXX";
  assert(mkdtemp(tmp));
  const std::string root = fs::canonical(tmp).string();
  const std::string source = root + "/input", set = root + "/set";
  const std::string manifest = set + "/manifest.listi-parts", output = root + "/joined";
  const std::string p1 = set + "/part-00001", p2 = set + "/part-00002", p3 = set + "/part-00003";
  const std::string bytes = std::string(70000, 'a') + std::string(70000, 'b') + std::string("\0z", 2);
  Write(source, bytes);
  Reject([&] { SplitFile(source, set, 0); });
  Reject([&] { SplitFile(source, set, 1); });
  assert(!fs::exists(set));
  assert(SplitFile(source, set, 70000) == 3);
  assert(Read(p1) == bytes.substr(0, 70000) && Read(p2) == bytes.substr(70000, 70000) &&
         Read(p3) == bytes.substr(140000));
  const auto saved = Read(manifest);
  Reject([&] { SplitFile(source, set, 30); });
  assert(Read(manifest) == saved);
  CombineFileParts(manifest, output);
  assert(Read(output) == bytes);
  Write(output, "leave me alone");
  Reject([&] { CombineFileParts(manifest, output); });
  assert(Read(output) == "leave me alone");
  assert(fs::remove(output));
  const auto failure = [&] {
    Reject([&] { CombineFileParts(manifest, output); });
    assert(!fs::exists(output) && Read(source) == bytes);
  };
  fs::rename(p3, p3 + ".missing");
  failure();
  fs::rename(p3 + ".missing", p3);
  fs::rename(p1, p1 + ".saved");
  fs::rename(p2, p1);
  fs::rename(p1 + ".saved", p2);
  failure();
  Write(p1, bytes.substr(0, 70000)); Write(p2, bytes.substr(70000, 70000));
  Write(p3, "XX");
  failure();
  Write(p3, bytes.substr(140000));
  auto first = saved.find("part-00001 "), second = saved.find("part-00002 ");
  auto third = saved.find("part-00003 ");
  assert(first < second && second < third && third != std::string::npos);
  Write(manifest, saved.substr(0, first) + saved.substr(second, third - second) +
                  saved.substr(first, second - first) + saved.substr(third));
  failure();
  auto wrongHash = saved;
  auto digest = wrongHash.find(' ', wrongHash.find(' ') + 1) + 1;
  wrongHash[digest] = wrongHash[digest] == '0' ? '1' : '0';
  Write(manifest, wrongHash);
  failure();
  Write(manifest, saved.substr(0, third));
  failure();
  Write(manifest, saved);
  bool proceed = true;
  TransferControl cancel;
  cancel.proceed = [&] { return proceed; };
  cancel.progress = [&](uint64_t increment) { if (increment == 65536) proceed = false; };
  try { CombineFileParts(manifest, output, {}, cancel); assert(false); }
  catch (const Cancelled &) {}
  const std::string marker = output + ".listi-incomplete";
  assert(!fs::exists(output) && !fs::exists(marker));
  Write(marker, "belongs to someone else");
  Reject([&] { CombineFileParts(manifest, output); });
  assert(Read(marker) == "belongs to someone else" && !fs::exists(output));
  assert(fs::remove(marker));

  TransferControl competingWriter;
  competingWriter.proceed = [&] {
    if (fs::exists(marker) && !fs::exists(output)) Write(output, "competing writer");
    return true;
  };
  Reject([&] { CombineFileParts(manifest, output, {}, competingWriter); });
  assert(Read(output) == "competing writer" && !fs::exists(marker));
  assert(fs::remove(output));

  // Simulate loss of the process, not an exception that would run cleanup.
  const pid_t child = fork();
  assert(child >= 0);
  if (child == 0) {
    TransferControl stopProcess;
    stopProcess.progress = [](uint64_t n) { if (n == 65536) _exit(42); };
    CombineFileParts(manifest, output, {}, stopProcess);
    _exit(1);
  }
  int status;
  assert(waitpid(child, &status, 0) == child && WIFEXITED(status) && WEXITSTATUS(status) == 42);
  assert(fs::file_size(output) == 65536 && Read(marker).find("Output filename: joined") != std::string::npos);
  const auto partial = Read(output), warning = Read(marker);
  Reject([&] { CombineFileParts(manifest, output); });
  assert(Read(output) == partial && Read(marker) == warning);
  assert(fs::remove(output) && fs::remove(marker));

  proceed = true;
  try { SplitFile(source, root + "/stopped", 70000, {}, cancel); assert(false); }
  catch (const Cancelled &) {}
  assert(!fs::exists(root + "/stopped/manifest.listi-parts"));
  assert(Read(source) == bytes && Read(manifest) == saved);
  CombineFileParts(manifest, output);
  assert(Read(output) == bytes && !fs::exists(marker));
  const std::string empty = root + "/empty", emptySet = root + "/empty set";
  Write(empty, "");
  assert(SplitFile(empty, emptySet, 10) == 0);
  CombineFileParts(emptySet + "/manifest.listi-parts", root + "/empty result");
  assert(Read(root + "/empty result").empty());
  fs::remove_all(root);
  puts("File parts: short final part, exact reconstruction, empty, occupied, missing, swapped, changed, manifest order/count/hash, cancellation and hard process stop OK");
}
