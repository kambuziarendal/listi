// SPDX-License-Identifier: MIT
#include "MusicTags.h"
#include <cassert>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <unistd.h>

namespace fs = std::filesystem;
using namespace std::string_literals;

static std::string BE(unsigned n, size_t bytes, unsigned bits = 8) {
  std::string value(bytes, '\0');
  while (bytes) {
    value[--bytes] = char(n & ((1u << bits) - 1));
    n >>= bits;
  }
  return value;
}

static std::string LE(unsigned n) {
  auto big = BE(n, 4);
  return {big.rbegin(), big.rend()};
}

static std::string Frame(int version, std::string name, const std::string &data) {
  return name + BE(data.size(), version == 2 ? 3 : 4, version == 4 ? 7 : 8) +
         (version == 2 ? ""s : "\0\0"s) + data;
}

static std::string ID3(int version, const std::string &frames, unsigned flags = 0) {
  return "ID3" + std::string{char(version), 0, char(flags)} + BE(frames.size(), 4, 7) + frames;
}

static Listi::MusicTags Read(const fs::path &path) {
  struct stat file;
  assert(lstat(path.c_str(), &file) == 0);
  return Listi::ReadMusicTags(path.string(), file);
}

static void Write(const fs::path &path, const std::string &data) {
  std::ofstream output(path, std::ios::binary);
  output << data;
  assert(output.good());
}

int main(int argc, char **argv) {
  if (argc == 2) {  // Can also compare against separately encoded musical fixtures.
    auto t = Read(argv[1]);
    std::cout << t.artist << '\n' << t.title << '\n' << t.album << '\n' << t.track << '\n';
    return 0;
  }
  char tmp[] = "/tmp/listi-embedded-music-XXXXXX";
  assert(mkdtemp(tmp));
  const fs::path root(tmp), mp3 = root / "01.Mp3", flac = root / "02.FLAC";
  assert(Listi::IsMusicFilename(mp3.string()) && Listi::IsMusicFilename(flac.string()));
  assert(!Listi::IsMusicFilename(mp3.string() + ".txt"));

  // UTF-16LE surrogate pair, Latin-1, UTF-16BE and UTF-8 with a track total.
  const auto title = "\x01\xff\xfe" "F\x00\x3c\xd8\xb5\xdf"s;
  auto frames = Frame(3, "TIT2", title) + Frame(3, "TPE1", "\x00" "Bj\xf8rk"s) +
           Frame(3, "TALB", "\x02\x00\xd8"s) + Frame(3, "TRCK", "\x03" "09/12"s);
  Write(mp3, ID3(3, frames));
  auto t = Read(mp3);
  assert(t.title == "F🎵" && t.artist == "Bjørk" && t.album == "Ø" && t.track == 9);

  auto unsync = [](std::string value) {
    for (size_t i = 0; i + 1 < value.size(); ++i) {
      if (uint8_t(value[i]) == 0xff && (value[i + 1] == 0 || uint8_t(value[i + 1]) >= 0xe0))
        value.insert(++i, 1, 0);
    }
    return value;
  };
  Write(mp3, ID3(3, unsync(frames), 0x80));
  t = Read(mp3);
  assert(t.title == "F🎵" && t.album == "Ø" && t.track == 9);
  Write(mp3, ID3(4, Frame(4, "TIT2", unsync(title)), 0x80));
  assert(Read(mp3).title == "F🎵");

  Write(mp3, ID3(2, Frame(2, "TT2", "\0Song"s) + Frame(2, "TRK", "\0-1"s)));
  t = Read(mp3);
  assert(t.title == "Song" && !t.track);

  // A large picture must not hide the small text frame after it.
  frames = Frame(4, "APIC", std::string(1024 * 1024, 'a')) +
           Frame(4, "TIT2", "\x03" "Første\0Ignore"s) + Frame(4, "TPE1", "\x03\xff"s);
  std::string v1(128, '\0');
  v1.replace(0, 3, "TAG");
  v1.replace(3, 3, "old");
  v1.replace(33, 5, "J\xf8rns");
  v1[126] = 13;
  Write(mp3, ID3(4, frames) + v1);
  t = Read(mp3);
  assert(t.title == "Første" && t.artist == "Jørns" && t.track == 13);

  std::string comments = LE(6) + "vendor" + LE(5);
  for (const std::string &field : {"artist=Renée"s, "TITLE=Ås"s, "ALBUM=Nord"s,
                                   "tracknumber=05/10"s, "TITLE=ignore duplicate"s})
    comments += LE(field.size()) + field;
  const std::string flacFile = "fLaC"s + "\0"s + BE(34, 3) + std::string(34, 0) +
      "\x06"s + BE(100000, 3) + std::string(100000, 'z') +
      "\x84"s + BE(comments.size(), 3) + comments;
  Write(flac, flacFile);
  t = Read(flac);
  assert(t.title == "Ås" && t.artist == "Renée" && t.album == "Nord" && t.track == 5);
  const auto link = root / "link.flac";
  fs::create_symlink(flac, link);
  assert(Read(link).title.empty());
  struct stat before;
  assert(lstat(flac.c_str(), &before) == 0);
  fs::rename(flac, root / "old");
  Write(flac, flacFile);
  assert(Listi::ReadMusicTags(flac.string(), before).title.empty());
  Write(flac, flacFile.substr(0, flacFile.size() - 1));
  assert(Read(flac).title.empty());
  Write(mp3, "ID3\x04\x00\x00\xff\xff\xff\xff"s + frames);
  assert(Read(mp3).title.empty());
  fs::remove_all(root);
  std::cout << "PASS embedded FLAC Vorbis, ID3v2.2/3/4, ID3v1.1, Unicode, numeric track, large picture, stale/link/truncated input\n";
}
