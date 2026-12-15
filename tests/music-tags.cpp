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

static Listi::MusicTags Read(const fs::path &path, bool album = false) {
  struct stat file;
  assert(lstat(path.c_str(), &file) == 0);
  return album ? Listi::ReadAlbumTags(path.string(), file)
               : Listi::ReadMusicTags(path.string(), file);
}

static std::string Block(unsigned type, const std::string &data) {
  return char(type) + BE(data.size(), 3) + data;
}

static std::string Picture(unsigned type, const std::string &mime, const std::string &image) {
  return BE(type, 4) + BE(mime.size(), 4) + mime + BE(0, 4) +
         BE(1, 4) + BE(1, 4) + BE(24, 4) + BE(0, 4) + BE(image.size(), 4) + image;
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
  v1.replace(93, 4, "1999");
  v1[126] = 13;
  Write(mp3, ID3(4, frames) + v1);
  t = Read(mp3);
  assert(t.title == "Første" && t.artist == "Jørns" && t.track == 13);
  t = Read(mp3, true);
  assert(t.date == "1999" && t.year == 1999 && !t.disc && !t.durationMs && t.cover.empty());

  const auto back = "\xff\xd8\xff\xd9"s;
  const auto front = "\x89PNG\r\n\x1a\n"s;
  const auto backPicture = "\0image/jpeg\0\x04\0"s + back;
  // A NUL in one byte of a UTF-16 character must not end the description.
  const auto frontPicture = "\x01image/png\0\x03\xff\xfe" "A\0\0\0"s + front;
  const auto albumFrames = Frame(4, "APIC", backPicture) +
      Frame(4, "APIC", "\0-->\0\x03\0https://example.invalid/cover"s) +
      Frame(4, "APIC", unsync(frontPicture)) +
      Frame(4, "TPOS", "\x03" "02/03"s) + Frame(4, "TDRC", "\x03" "2025-11-08"s) +
      Frame(4, "TPE2", "\x03" "Diverse artister"s) + Frame(4, "TLEN", "\x03" "345678"s);
  Write(mp3, ID3(4, albumFrames, 0x80) + v1);
  t = Read(mp3, true);
  assert(t.date == "2025-11-08" && t.year == 2025 && t.disc == 2 && t.albumArtist == "Diverse artister" &&
         t.durationMs == 345678 && t.cover == std::vector<uint8_t>(front.begin(), front.end()));
  t = Read(mp3);
  assert(!t.year && !t.disc && !t.durationMs && t.cover.empty() && t.albumArtist.empty());

  Write(mp3, ID3(2, Frame(2, "PIC", "\0JPG\x04\0"s + back) + Frame(2, "TPA", "\0"s "1"s) +
                    Frame(2, "TLE", "\0"s "9223372036854775808"s)));
  t = Read(mp3, true);
  assert(t.disc == 1 && !t.durationMs && t.cover == std::vector<uint8_t>(back.begin(), back.end()));

  std::string comments = LE(6) + "vendor" + LE(8);
  for (const std::string &field : {"artist=Renée"s, "TITLE=Ås"s, "ALBUM=Nord"s,
                                   "tracknumber=05/10"s, "TITLE=ignore duplicate"s,
                                   "album artist=Samling"s, "discnumber=2/4"s, "DATE=2022-06"s})
    comments += LE(field.size()) + field;
  const std::string flacFile = "fLaC"s + "\0"s + BE(34, 3) + std::string(34, 0) +
      "\x06"s + BE(100000, 3) + std::string(100000, 'z') +
      "\x84"s + BE(comments.size(), 3) + comments;
  Write(flac, flacFile);
  t = Read(flac);
  assert(t.title == "Ås" && t.artist == "Renée" && t.album == "Nord" && t.track == 5);
  const auto streamInfo = std::string(10, '\0') + BE((48000u << 4) | 0x0b, 3) +
                          "\xf0"s + BE(48000 * 61 + 24000, 4) + std::string(16, '\0');
  const auto badLength = Picture(3, "image/png", front).substr(0, 41);
  const auto large = Picture(3, "image/png", std::string(8 * 1024 * 1024 + 1, 'z'));
  Write(flac, "fLaC" + Block(0, streamInfo) + Block(6, Picture(4, "image/jpeg", back)) +
              Block(4, comments) + Block(6, badLength) + Block(6, large) +
              Block(0x86, Picture(3, "image/png", front)));
  t = Read(flac, true);
  assert(t.title == "Ås" && t.track == 5 && t.date == "2022-06" && t.year == 2022 && t.disc == 2 &&
         t.albumArtist == "Samling" && t.durationMs == 61500 &&
         t.cover == std::vector<uint8_t>(front.begin(), front.end()));
  t = Read(flac);
  assert(t.title == "Ås" && !t.year && !t.disc && !t.durationMs && t.cover.empty());
  // Large ID3 padding must not conceal the native 24-bit, 96 kHz stream.
  const auto hires = std::string(10, '\0') + BE((96000u << 4) | 3, 3) +
                     "\x70"s + BE(192000, 4) + std::string(16, '\0');
  const auto native = "fLaC" + Block(0, hires) + Block(4, comments) +
                      Block(0x86, Picture(3, "image/png", front));
  for (const auto &prefix : {ID3(3, std::string(2 << 20, '\0')),
                             ID3(4, "", 16) + "3DI\4\0\x10\0\0\0\0"s}) {
    Write(flac, prefix + native);
    assert(Read(flac).title == "Ås");
    t = Read(flac, true);
    assert(t.artist == "Renée" && t.album == "Nord" && t.track == 5 && t.durationMs == 2000);
    assert(t.cover == std::vector<uint8_t>(front.begin(), front.end()));
  }
  const auto link = root / "link.flac";
  fs::create_symlink(flac, link);
  assert(Read(link).title.empty());
  assert(Read(link, true).cover.empty());
  struct stat before;
  assert(lstat(flac.c_str(), &before) == 0);
  fs::rename(flac, root / "old");
  Write(flac, flacFile);
  assert(Listi::ReadMusicTags(flac.string(), before).title.empty());
  assert(Listi::ReadAlbumTags(flac.string(), before).title.empty());
  Write(flac, flacFile.substr(0, flacFile.size() - 1));
  assert(Read(flac).title.empty());
  Write(mp3, "ID3\x04\x00\x00\xff\xff\xff\xff"s + frames);
  assert(Read(mp3).title.empty());
  t = Read(mp3, true);
  assert(t.title.empty() && t.cover.empty() && !t.year && !t.durationMs);
  fs::remove_all(root);
  std::cout << "PASS embedded FLAC Vorbis, ID3v2.2/3/4, ID3v1.1, Unicode, album metadata, "
               "bounded front artwork, stale/link/truncated input\n";
}
