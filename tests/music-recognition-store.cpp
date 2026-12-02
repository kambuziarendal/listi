// SPDX-License-Identifier: MIT
#include "MusicRecognitionStore.h"
#include <String.h>
#include <cassert>
#include <filesystem>
#include <fstream>
#include <sys/wait.h>
#include <unistd.h>

namespace fs = std::filesystem;
using namespace Listi;
static fs::path settings;
extern "C" BString __wrap__Z12SettingsPathPKc(const char *name) {
  return (settings / name).c_str();
}

static MusicTags Read(const std::string& path) {
  struct stat file;
  assert(!lstat(path.c_str(), &file));
  return RecognizedMusicTags(path, file);
}

static MusicEditionSelection Edition(const std::string& path) {
  struct stat file;
  assert(!lstat(path.c_str(), &file));
  return RecognizedMusicEdition(path, file);
}

const MusicEditionSelection firstEdition{"00000000-0000-0000-0000-000000000010",
                                        "00000000-0000-0000-0000-000000000020", 2, 1};

int main(int argc, char** argv) {
  if (argc == 3) {
    settings = argv[1];
    const auto tags = Read(argv[2]);
    const auto edition = Edition(argv[2]);
    assert(edition.releaseId == firstEdition.releaseId && edition.trackId == firstEdition.trackId &&
           edition.disc == 2 && edition.position == 1);
    assert(tags.title == "Chosen FLAC" && tags.artist == "Artist" && tags.track == 2);
    return 0;
  }
  char scratch[] = "/tmp/listi-music-store-XXXXXX";
  assert(mkdtemp(scratch));
  settings = fs::canonical(scratch);
  const auto album = settings / "album";
  fs::create_directory(album);
  const std::string a = (album / "01.mp3").string(), b = (album / "02.FLAC").string();
  std::ofstream(a) << "mp3 payload";
  std::ofstream(b) << "flac payload";
  std::ofstream(album / "sleeve.png") << "cover";
  fs::create_symlink(a, album / "link.mp3");
  const auto tracks = ExpandMusicSelection({album.string()});
  assert(tracks.size() == 2 && tracks[0].path == a && tracks[1].path == b);
  assert(ExpandMusicSelection({b,a})[0].path == b);
  bool canceled = false;
  try { ExpandMusicSelection({album.string()}, [] { return true; }); }
  catch (const std::runtime_error&) { canceled = true; }
  assert(canceled);
  assert(Read(a).title.empty() && !fs::exists(settings / "Listi_music_recognition"));
  // An individual choice has no edition; an explicit edition survives a restart.
  SaveRecognizedMusic({{tracks[0], {"Artist","Chosen MP3","Release",1}},
                       {tracks[1], {"Artist","Chosen FLAC","Release",2}, firstEdition}});
  assert(Edition(a).releaseId.empty());
  assert(Read(a).title == "Chosen MP3" && Read(b).title == "Chosen FLAC");
  const auto pid = fork();
  assert(pid >= 0);
  if (pid == 0) {
    execl(argv[0], argv[0], settings.c_str(), b.c_str(), nullptr);
    _exit(1);
  }
  int status = 0;
  assert(waitpid(pid, &status, 0) == pid && WIFEXITED(status) && WEXITSTATUS(status) == 0);
  // Another edition of the same title replaces the previous identity. Its
  // edition alone can be certain even when no occurrence was matched exactly.
  const MusicEditionSelection alternate{"00000000-0000-0000-0000-000000000011", "", 0, 0};
  const auto tags = Read(b);
  SaveRecognizedMusic({{tracks[1], tags, alternate}});
  assert(Edition(b).releaseId == alternate.releaseId && Edition(b).trackId.empty());
  SaveRecognizedMusic({{tracks[1], tags}});
  assert(Edition(b).releaseId.empty());
  SaveRecognizedMusic({{tracks[1], tags, firstEdition}});
  fs::rename(b, album / "moved.flac");
  std::ofstream(b) << "flac payload";
  assert(Read(b).title.empty() && Edition(b).releaseId.empty());
  bool changed = false;
  try {
    SaveRecognizedMusic({{tracks[0], {"Artist","Wrong","Other",1}}, {tracks[1], {"Artist","Wrong","Other",2}}});
  } catch (const std::runtime_error&) { changed = true; }
  assert(changed && Read(a).title == "Chosen MP3" && Read(b).title.empty());
  fs::remove_all(settings);
  puts("PASS album expansion, ordered selection, cancel, durable choices, replacement and atomic refusal");
}
