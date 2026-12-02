// SPDX-License-Identifier: MIT
#include "BulkRename.h"
#include "JobSnapshot.h"
#include "MusicRecognitionStore.h"
#include <Application.h>
#include <Node.h>
#include <String.h>
#include <fs_attr.h>
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <unistd.h>

using namespace Listi;
namespace fs = std::filesystem;

static fs::path settings;
extern "C" BString __wrap__Z12SettingsPathPKc(const char *name) {
  return (settings / name).c_str();
}

static std::string Read(const fs::path &path) {
  std::ifstream input(path, std::ios::binary);
  assert(input);
  return {std::istreambuf_iterator<char>(input), {}};
}

static std::string WriteTagged(const fs::path &path, const std::string &title, char track) {
  std::string tag(128, 0);
  tag.replace(0, 3, "TAG");
  tag.replace(3, title.size(), title);
  tag.replace(33, 6, "Artist");
  tag[126] = track;
  const std::string data = "fixture payload" + tag;
  std::ofstream(path, std::ios::binary) << data;
  return data;
}

static void Accept(const fs::path &path, const std::string &title) {
  const auto sources = ExpandMusicSelection({path.string()});
  SaveRecognizedMusic({{sources.at(0), {"", title, "", 0}}});
}

static void SetTitle(const fs::path &path, const char *title) {
  BNode node(path.c_str());
  const BString value(title);
  assert(node.WriteAttrString("Media:Title", &value) == B_OK);
}

static void CheckFile(const fs::path &path, const std::string &bytes) {
  assert(Read(path) == bytes);
  BNode node(path.c_str());
  attr_info info;
  const std::string title = "From Tracker";
  assert(node.GetAttrInfo("Media:Title", &info) == B_OK &&
         info.type == B_STRING_TYPE && info.size == off_t(title.size() + 1));
  BString read;
  assert(node.ReadAttrString("Media:Title", &read) == B_OK && read == title.c_str());
}

int main() {
  char temp[] = "/boot/home/listi-rename-music-XXXXXX";
  assert(mkdtemp(temp));
  settings = fs::canonical(temp);
  BApplication app("application/x-vnd.Listi-BulkMusicTest");
  const auto folder = settings / "album";
  assert(fs::create_directory(folder));
  const auto a = folder / "take.one.Mp3", b = folder / "take.two.Mp3";
  const auto aBytes = WriteTagged(a, "From ID3", 2), bBytes = WriteTagged(b, "B side", 7);
  SetTitle(a, "From Tracker");
  const auto frozen = FreezeBulkRename(folder.string(), {a.string(), b.string()});
  BulkRenameOptions options;
  options.musicTemplate = "{track} - {title}";
  const auto preview = [&] { return PreviewBulkRename(frozen, options); };
  const auto enqueue = [](const BulkRenamePreview &p) { return DecodeJob(EncodeJob(p.job, 'qtag')); };

  auto initial = preview();
  assert(initial.HasValidChanges() && initial.rows[0].after == "2 - From Tracker.Mp3" &&
         initial.rows[1].after == "7 - B side.Mp3");
  Accept(a, "Høst");
  const auto accepted = preview();
  assert(accepted.HasValidChanges() && accepted.rows[0].before == a.filename().string() &&
         accepted.rows[0].after == "2 - Høst.Mp3");
  const auto outA = folder / accepted.rows[0].after, outB = folder / accepted.rows[1].after;
  assert(!fs::exists(outA) && !fs::exists(outB));
  CheckFile(a, aBytes);
  assert(Read(b) == bBytes);

  // Updating only Listi's private choice does not change the source inode or its attributes.
  const auto oldJob = enqueue(accepted);
  Accept(a, "Revised title");
  auto rejected = Run(oldJob, {});
  assert(rejected.completed == 0 && !rejected.errors.empty() && !rejected.bulkRenameUndo);
  CheckFile(a, aBytes);
  assert(Read(b) == bBytes && !fs::exists(outA) && !fs::exists(outB));

  options.musicTemplate = "{album} - {title}";
  auto missing = preview();
  assert(!missing.HasValidChanges() && !missing.rows[0].error.empty() && !missing.rows[1].error.empty());
  options.musicTemplate = "{artist}";
  auto duplicate = preview();
  assert(!duplicate.HasValidChanges() && duplicate.blocked == 2);
  options.musicTemplate = "{track} - {title}";
  Accept(a, "side/other");
  auto illegal = preview();
  assert(!illegal.HasValidChanges() && !illegal.rows[0].error.empty());

  Accept(a, "Høst");
  const auto planned = preview();
  assert(planned.HasValidChanges());
  std::ofstream(outB) << "occupied";
  assert(!preview().HasValidChanges());
  rejected = Run(enqueue(planned), {});
  assert(!rejected.completed && !rejected.errors.empty() && !fs::exists(outA) &&
         Read(outB) == "occupied" && Read(b) == bBytes);
  CheckFile(a, aBytes);
  fs::remove(outB);

  const auto beforeEdit = preview();
  SetTitle(b, "Externally edited");
  rejected = Run(enqueue(beforeEdit), {});
  assert(!rejected.completed && !rejected.errors.empty() && !fs::exists(outA) && !fs::exists(outB));
  BNode node(b.c_str());
  assert(node.RemoveAttr("Media:Title") == B_OK);
  node.Unset();

  const auto result = Run(enqueue(preview()), {});
  assert(result.completed == 2 && result.errors.empty() && result.bulkRenameUndo);
  assert(!fs::exists(a) && !fs::exists(b));
  CheckFile(outA, aBytes);
  assert(Read(outB) == bBytes);
  const auto undo = Run(*result.bulkRenameUndo, {});
  assert(undo.completed == 2 && undo.errors.empty() && !fs::exists(outA) && !fs::exists(outB));
  CheckFile(a, aBytes);
  assert(Read(b) == bBytes);
  fs::remove_all(settings);
  puts("PASS tag preview, embedded/BFS/accepted precedence, extension, missing/invalid/duplicate,"
       " changed choice and metadata, occupied target, queued Apply, attribute and byte readback, Undo");
}
