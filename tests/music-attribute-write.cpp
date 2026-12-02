// SPDX-License-Identifier: MIT
#include "MusicAttributeWrite.h"
#include "MusicRecognitionStore.h"
#include <Application.h>
#include <File.h>
#include <fs_attr.h>
#include <String.h>
#include <algorithm>
#include <cassert>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <unistd.h>

namespace fs = std::filesystem;
using namespace Listi;

static fs::path settings;

extern "C" BString __wrap__Z12SettingsPathPKc(const char* name) {
  return (settings / name).c_str();
}

template<class F> static void Refuses(F action) {
  bool refused = false;
  try { action(); } catch (const std::exception&) { refused = true; }
  assert(refused);
}

static size_t Row(const MusicAttributeWrite& preview, const char* name) {
  const auto& rows = preview.Fields();
  const auto i = std::find_if(rows.begin(), rows.end(), [&](const auto& r) { return r.name == name; });
  assert(i != rows.end());
  return size_t(i - rows.begin());
}

// Inspect the actual BFS type, length and complete bytes, independently of the preview/formatter.
static void Exact(const fs::path& path, const char* key, type_code type, const void* bytes, size_t size) {
  BFile node(path.c_str(), B_READ_ONLY);
  attr_info info;
  assert(node.GetAttrInfo(key, &info) == B_OK && info.type == type && info.size == off_t(size));
  std::vector<char> data(size);
  assert(node.ReadAttr(key, type, 0, data.data(), size) == ssize_t(size));
  assert(memcmp(data.data(), bytes, size) == 0);
}

static void Missing(const fs::path& path, const char* key) {
  BFile node(path.c_str(), B_READ_ONLY);
  attr_info info;
  assert(node.GetAttrInfo(key, &info) == B_ENTRY_NOT_FOUND);
}

static void Set(const fs::path& path, const char* key, type_code type, const void* bytes, size_t size) {
  BFile node(path.c_str(), B_READ_WRITE);
  assert(node.WriteAttr(key, type, 0, bytes, size) == ssize_t(size));
}

static void Accept(const fs::path& path, const MusicTags& tags, const MusicEditionSelection& edition = {}) {
  const auto track = ExpandMusicSelection({path.string()}).at(0);
  SaveRecognizedMusic({{track, tags, edition}});
}

static struct stat State(const fs::path& path) {
  struct stat st{};
  assert(lstat(path.c_str(), &st) == 0);
  return st;
}

int main() {
  char dir[] = "/boot/home/listi-attribute-write-XXXXXX";
  assert(mkdtemp(dir));
  settings = fs::canonical(dir);
  BApplication app("application/x-vnd.Listi-MusicAttributeTest");
  const auto path = settings / "Åpen låt.mp3";
  const std::string audio("fake audio\x00\xff", 12);
  std::ofstream(path, std::ios::binary).write(audio.data(), audio.size());
  const char oldTitle[] = "Old title with a longer suffix", oldArtist[] = "Existing artist";
  const uint32 legacyAlbum = 871;
  const char opaque[] = {0, char(0xff), 0, char(0xac)};
  Set(path, "Media:Title", B_STRING_TYPE, oldTitle, sizeof(oldTitle));
  Set(path, "Audio:Artist", B_STRING_TYPE, oldArtist, sizeof(oldArtist));
  Set(path, "Audio:Album", B_UINT32_TYPE, &legacyAlbum, sizeof(legacyAlbum));
  Set(path, "QA:Other", B_RAW_TYPE, opaque, sizeof(opaque));
  const auto original = State(path);
  const MusicTags tags{"Bjørk", "Blå", "Release", 7};
  Refuses([&] { MusicAttributeWrite noChoice(path.string()); });
  const MusicEditionSelection acceptedEdition{"00000000-0000-0000-0000-000000000030",
                                              "00000000-0000-0000-0000-000000000040", 1, 7};
  Accept(path, tags, acceptedEdition);
  MusicAttributeWrite preview(path.string());
  const auto title = Row(preview, "Media:Title"), track = Row(preview, "Audio:Track");
  const auto artist = Row(preview, "Audio:Artist"), album = Row(preview, "Audio:Album");
  assert(preview.Fields()[title].selectable && preview.Fields()[title].type == B_STRING_TYPE);
  assert(preview.Fields()[title].before.find(oldTitle) != std::string::npos &&
         preview.Fields()[title].after.find(tags.title) != std::string::npos);
  assert(preview.Fields()[track].selectable && preview.Fields()[track].type == B_INT32_TYPE);
  assert(preview.Fields()[artist].selectable && !preview.Fields()[album].selectable);
  Refuses([&] { preview.Apply({title, album}); });
  Exact(path, "Media:Title", B_STRING_TYPE, oldTitle, sizeof(oldTitle));
  Missing(path, "Audio:Track");
  // A new preview after invalid input, just as when the window was closed.
  MusicAttributeWrite fresh(path.string());
  assert(fresh.Apply({Row(fresh, "Media:Title"), Row(fresh, "Audio:Track")}) == 2);
  Exact(path, "Media:Title", B_STRING_TYPE, tags.title.c_str(), tags.title.size() + 1);
  const int32 number = 7;
  Exact(path, "Audio:Track", B_INT32_TYPE, &number, sizeof(number));
  Exact(path, "Audio:Artist", B_STRING_TYPE, oldArtist, sizeof(oldArtist));
  Exact(path, "Audio:Album", B_UINT32_TYPE, &legacyAlbum, sizeof(legacyAlbum));
  Exact(path, "QA:Other", B_RAW_TYPE, opaque, sizeof(opaque));
  const auto after = State(path);
  assert(original.st_dev == after.st_dev && original.st_ino == after.st_ino &&
         original.st_size == after.st_size && original.st_mode == after.st_mode);
  std::ifstream input(path, std::ios::binary);
  assert(std::string(std::istreambuf_iterator<char>(input), {}) == audio);
  const auto retained = RecognizedMusicEdition(path.string(), after);
  assert(retained.releaseId == acceptedEdition.releaseId && retained.trackId == acceptedEdition.trackId);
  auto privateTags = RecognizedMusicTags(path.string(), after);
  assert(privateTags.title == tags.title && privateTags.artist == tags.artist && privateTags.track == 7);

  // Even if the first selected field is safe, do not touch it when the last field is stale.
  Accept(path, {"Another artist", "Another title", "", 0});
  MusicAttributeWrite stale(path.string());
  assert(stale.Fields().size() == 2); // No guessed album or track value.
  const char external[] = "External title";
  Set(path, "Media:Title", B_STRING_TYPE, external, sizeof(external));
  Refuses([&] { stale.Apply({Row(stale, "Audio:Artist"), Row(stale, "Media:Title")}); });
  Exact(path, "Audio:Artist", B_STRING_TYPE, oldArtist, sizeof(oldArtist));
  Exact(path, "Media:Title", B_STRING_TYPE, external, sizeof(external));

  // A different accepted match can also replace a preview without touching the file.
  Accept(path, tags);
  MusicAttributeWrite oldMatch(path.string());
  Accept(path, {"New artist", "Another recording", "", 0});
  Refuses([&] { oldMatch.Apply({Row(oldMatch, "Audio:Artist")}); });
  Exact(path, "Audio:Artist", B_STRING_TYPE, oldArtist, sizeof(oldArtist));
  assert(RecognizedMusicTags(path.string(), State(path)).artist == "New artist");

  // Identical file bytes at the old path do not authorize a different BFS node.
  Accept(path, tags);
  MusicAttributeWrite replaced(path.string());
  const auto moved = settings / "old.mp3";
  fs::rename(path, moved);
  std::ofstream(path, std::ios::binary).write(audio.data(), audio.size());
  Refuses([&] { replaced.Apply({Row(replaced, "Audio:Artist")}); });
  Exact(moved, "Audio:Artist", B_STRING_TYPE, oldArtist, sizeof(oldArtist));
  Missing(path, "Audio:Artist");
  // A read-only file on a writable BFS volume is also ineligible.
  assert(chmod(path.c_str(), 0444) == 0);
  Accept(path, tags);
  MusicAttributeWrite protectedFile(path.string());
  assert(protectedFile.ReadOnly());
  for (const auto& field : protectedFile.Fields()) assert(!field.selectable);
  Refuses([&] { protectedFile.Apply({Row(protectedFile, "Audio:Artist")}); });
  Missing(path, "Audio:Artist");
  fs::remove_all(settings);
  puts("PASS private acceptance, typed selective writes, unchanged bytes and other metadata, stale attributes and replaced source");
}
