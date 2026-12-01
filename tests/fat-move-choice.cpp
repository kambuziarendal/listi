// SPDX-License-Identifier: MIT
// Real BFS/FAT transfers. Substitute only the named MIME read or a single
// returned readback byte in scenarios a stock (attribute-less) driver cannot supply.
#include "FileOperation.h"
#include "TransferCommand.h"
#include "Trash.h"
#include <Application.h>
#include <Node.h>
#include <fs_attr.h>
#include <fs_info.h>
#include <algorithm>
#include <cassert>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <unistd.h>

namespace fs = std::filesystem;
using namespace Listi;
namespace {
enum class Case { Match, Bytes, Type, Length, FinalChanged, CorruptRead, DeniedRead, Stock };
Case scenario;
fs::path dest, final;
const char mime[] = "text/plain";
const std::string payload("saved text\0with bytes", 21);
bool SameFile(int fd, const fs::path &path) {
  struct stat a, b;
  return !fstat(fd, &a) && !lstat(path.c_str(), &b) && a.st_dev == b.st_dev && a.st_ino == b.st_ino;
}
bool VirtualMime(int fd, const char *name) {
  if (scenario == Case::Stock || strcmp(name, "BEOS:TYPE")) return false;
  if (SameFile(fd, final)) return true;
  for (auto &entry : fs::directory_iterator(dest))
    if (entry.is_directory() && entry.path().extension() == ".probe" &&
        SameFile(fd, entry.path() / final.filename())) return true;
  return false; // Never give .listi-copy-*.tmp the matching value.
}
std::string Read(const fs::path &path) {
  std::ifstream in(path, std::ios::binary);
  assert(in);
  return {std::istreambuf_iterator<char>(in), {}};
}
fs::path Scratch(const fs::path &parent) {
  std::string path = (parent / "listi-fat-choice-XXXXXX").string();
  assert(mkdtemp(path.data()));
  return fs::canonical(path);
}
void Tag(const fs::path &path) {
  assert(BNode(path.c_str()).WriteAttr("BEOS:TYPE", B_MIME_STRING_TYPE, 0, mime, sizeof(mime)) == sizeof(mime));
}
void Restore(const Result &r, const fs::path &source) {
  auto it = std::find_if(r.outcomes.begin(), r.outcomes.end(),
      [&](const auto &row) { return row.source == source.string(); });
  const std::string prefix = "Original kept in Trash: ";
  assert(it != r.outcomes.end() && it->status == "moved" && it->detail.rfind(prefix, 0) == 0);
  assert(!fs::exists(source) && RestoreFromTrash(it->detail.substr(prefix.size())) == source.string());
}
}
extern "C" int __real_fs_stat_attr(int, const char *, attr_info *);
extern "C" int __wrap_fs_stat_attr(int fd, const char *name, attr_info *info) {
  if (!VirtualMime(fd, name)) return __real_fs_stat_attr(fd, name, info);
  info->type = scenario == Case::Type ? B_RAW_TYPE : B_MIME_STRING_TYPE;
  info->size = scenario == Case::Length ? sizeof(mime) - 1 : sizeof(mime);
  return 0;
}
extern "C" ssize_t __real_fs_read_attr(int, const char *, uint32, off_t, void *, size_t);
extern "C" ssize_t __wrap_fs_read_attr(int fd, const char *name, uint32 type, off_t pos, void *buf, size_t size) {
  if (!VirtualMime(fd, name)) return __real_fs_read_attr(fd, name, type, pos, buf, size);
  if (scenario == Case::DeniedRead) { errno = EACCES; return -1; }
  assert(pos == 0 && size == sizeof(mime) && type == B_MIME_STRING_TYPE);
  memcpy(buf, mime, size);
  if (scenario == Case::Bytes || (scenario == Case::FinalChanged && SameFile(fd, final)))
    static_cast<char *>(buf)[size-1] = '!'; // A different trailing byte also matters.
  return size;
}
extern "C" ssize_t __real_pread(int, void *, size_t, off_t);
extern "C" ssize_t __wrap_pread(int fd, void *buf, size_t n, off_t pos) {
  const auto bytes = __real_pread(fd, buf, n, pos);
  if (bytes > 0 && scenario == Case::CorruptRead && SameFile(fd, final))
    static_cast<char *>(buf)[0] ^= 1;
  return bytes;
}
int main() {
  const char *volume = getenv("LISTI_TEST_FAT_MOVE_DIR");
  if (!volume) { puts("SKIP fat-move-choice: set LISTI_TEST_FAT_MOVE_DIR on a disposable FAT volume."); return 0; }
  BApplication app("application/x-vnd.Listi-FAT-choice");
  auto local = Scratch("/tmp");
  dest = Scratch(volume);
  struct stat a, b;
  fs_info info;
  assert(!stat(local.c_str(), &a) && !stat(dest.c_str(), &b) && a.st_dev != b.st_dev);
  assert(!fs_stat_dev(b.st_dev, &info) && !strcmp(info.fsh_name, "fat"));
  auto source = local / "TEST.TXT";
  final = dest / source.filename();
  std::ofstream(source, std::ios::binary) << payload;
  Tag(source);
  int prompts = 0;
  bool allow = false;
  Hooks hooks;
  hooks.confirmFatMoveCopy = [&](const auto &path, const auto &output, const auto &attr) {
    assert(path == source.string() && output == final.string() && !attr.empty());
    assert(!fs::exists(final)); // No visible final target before consent.
    ++prompts;
    return allow;
  };
  // Stock implementations differ: a FAT filename may supply a complete
  // MIME attribute even though arbitrary BFS attributes cannot be written.
  const fs::path natural = dest / "NATURAL.TXT";
  std::ofstream(natural) << "capability";
  BNode naturalNode(natural.c_str());
  attr_info naturalAttr;
  char naturalMime[sizeof(mime)];
  const bool stockMime = naturalNode.GetAttrInfo("BEOS:TYPE", &naturalAttr) == B_OK &&
      naturalAttr.type == B_MIME_STRING_TYPE && naturalAttr.size == sizeof(mime) &&
      naturalNode.ReadAttr("BEOS:TYPE", B_MIME_STRING_TYPE, 0, naturalMime, sizeof(naturalMime)) == sizeof(mime) &&
      std::memcmp(naturalMime, mime, sizeof(mime)) == 0;
  naturalNode.Unset();
  fs::remove(natural);
  printf("Stock FAT supplies byte-for-byte filename-derived text/plain: %s\n", stockMime ? "yes" : "no");
  auto move = [&](std::vector<std::string> roots) {
    auto r = Run(PrepareTransfer({Action::Move, roots, dest.string()}), hooks);
    for (auto &error : r.errors) printf("receipt: %s\n", error.c_str());
    for (auto &e : fs::directory_iterator(dest))
      assert(e.path().filename().string().find(".listi-") != 0);
    return r;
  };
  for (auto test : {Case::Match, Case::Bytes, Case::Type, Case::Length,
                    Case::FinalChanged, Case::CorruptRead, Case::DeniedRead, Case::Stock}) {
    scenario = test;
    prompts = 0;
    auto r = move({source.string()});
    if (test == Case::Match || (test == Case::Stock && stockMime)) {
      assert(!prompts && r.errors.empty() && r.completed == 1 && r.recoverableMoves == 1 && Read(final) == payload);
      Restore(r, source);
    } else if (test == Case::CorruptRead || test == Case::FinalChanged) {
      assert(!prompts && !r.completed && !r.recoverableMoves && r.errors.size() == 1 && Read(final) == payload);
    } else if (test == Case::DeniedRead) {
      assert(!prompts && !r.cancelled && !r.completed && r.errors.size() == 1 &&
             !fs::exists(final) && r.firstUnconfirmedStage.empty());
    } else {
      assert(prompts == 1 && r.cancelled && !r.completed && r.errors.empty() && !fs::exists(final));
    }
    assert(Read(source) == payload);
    if (fs::exists(final)) fs::remove(final);
  }
  puts("PASS final-name-only MIME match, type/size/bytes mismatch, stock MIME behavior, changed final MIME, failed probe read with cleanup and corrupt readback keep originals.");
  auto plain = local / "untyped";
  std::ofstream(plain) << "eligible";
  assert(BNode(source.c_str()).WriteAttr("be:encoding", B_STRING_TYPE, 0, "UTF-8", 6) == 6);
  allow = true;
  prompts = 0;
  auto mixed = move({source.string(), plain.string()});
  assert(prompts == 1 && !mixed.cancelled && mixed.errors.empty() && mixed.copiedInsteadOfMoved == 1 &&
      mixed.completed == 1 && mixed.completedRoots.size() == 1 && mixed.completedRoots[0].first == plain.string());
  assert(mixed.recoverableMoves == 1 && Read(source) == payload && Read(final) == payload && Read(dest / "untyped") == "eligible");
  assert(std::any_of(mixed.outcomes.begin(), mixed.outcomes.end(), [&](const auto &row) {
    return row.source == source.string() && row.status == "source-retained" &&
           row.detail.find("without Haiku attributes") != std::string::npos;
  }));
  attr_info saved;
  assert(BNode(source.c_str()).GetAttrInfo("be:encoding", &saved) == B_OK && saved.size == 6);
  Restore(mixed, plain);
  puts("PASS explicit bytes-only fallback and independent ordinary Move in the same selection; receipts, source metadata and Trash restore verified.");
  fs::remove_all(dest);
  fs::remove_all(local);
}
