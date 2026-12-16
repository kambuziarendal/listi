// SPDX-License-Identifier: MIT
#include "Album.h"
#include "AlbumArtwork.h"
#include "VirtualFile.h"
#include <Bitmap.h>

#include <Application.h>
#include <Node.h>
#include <String.h>
#include <algorithm>
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>
#include <unistd.h>

namespace fs = std::filesystem;
using namespace Listi;

static fs::path settings;
extern "C" BString __wrap__Z12SettingsPathPKc(const char *name) {
  return (settings / name).c_str();
}

static std::string ReadFile(const fs::path &path) {
  std::ifstream input(path, std::ios::binary);
  assert(input);
  return {std::istreambuf_iterator<char>(input), {}};
}

static void WriteAttr(BNode &file, const char *name, const char *value) {
  const BString data(value);
  assert(file.WriteAttrString(name, &data) == B_OK);
}

static void CheckLocalHealth() {
  // Same album, two independent discs. Track artists intentionally differ.
  std::vector<AlbumTrack> tracks(7);
  const int numbers[] = {1, 3, 3, 0, 1, 2, 0};
  for (size_t i = 0; i < tracks.size(); ++i) {
    auto &tags = tracks[i].tags;
    tags.album = "Release";
    tags.albumArtist = "Collective";
    tags.artist = std::to_string(i);
    tags.disc = i < 4 ? 1 : 2;
    tags.track = numbers[i];
  }
  assert(AlbumArtistStatus(tracks, 0, 7) == "Album artist: Collective");
  assert(DiscNumberingStatus(tracks, 0, 4) == "Local number gaps: 2; unnumbered: 1");
  assert(DiscNumberingStatus(tracks, 4, 6) == "No gaps between local numbers");
  assert(DiscNumberingStatus(tracks, 6, 7) == "Local numbering: unknown (no numbered tracks)");
  tracks[0].tags.albumArtist.clear();
  assert(AlbumArtistStatus(tracks, 0, 7) == "Album artist: Collective; unknown on 1");
  tracks[6].tags.albumArtist = "Other";
  assert(AlbumArtistStatus(tracks, 0, 7) ==
         "Album artist: inconsistent (Collective / Other); unknown on 1");
  assert(AlbumArtistStatus(tracks, 0, 1) == "Album artist: unknown");

  tracks[1].tags.track = std::numeric_limits<int32_t>::max();
  assert(DiscNumberingStatus(tracks, 0, 2) == "Local number gaps: 2-2147483646");
  tracks[0].tags.disc = 0;
  assert(DiscNumberingStatus(tracks, 0, 1) == "Local numbering: not assessed (album or disc unknown)");
  tracks[0].tags.album.clear();
  assert(AlbumArtistStatus(tracks, 0, 1) == "Album artist: not compared (album unknown)");
}

static void CheckEditionComparison() {
  AlbumEditionReply edition;
  edition.releaseId = "edition-a";
  edition.complete = true;
  edition.tracks = {{"a1", "Intro", 1, 1}, {"a2", "One", 1, 2},
                    {"a3", "Two", 2, 1}, {"a4", "Intro", 2, 2}};
  std::vector<AlbumTrack> local(2);
  local[0].edition = {"edition-a", "a1", 1, 1};
  local[1].edition = {"edition-a", "a3", 2, 1};
  assert(CompareAlbumEdition(local, edition) ==
         "Disc 1 missing locally:\n  2. One\nDisc 2 missing locally:\n  2. Intro");
  auto expectUncertain = [&] {
    assert(CompareAlbumEdition(local, edition).find("Not compared:") == 0);
  };
  edition.complete = false;
  expectUncertain();
  edition.complete = true;
  edition.releaseId = "edition-b";
  expectUncertain();
  edition.releaseId = "edition-a";
  local[1].edition.releaseId = "edition-b";
  expectUncertain();
  local[1].edition = {};
  expectUncertain();
  local[1].edition = local[0].edition;
  expectUncertain();
  local[1].edition = {"edition-a", "a3", 1, 2};
  expectUncertain();
  local[1].edition = {"edition-a", "a3", 2, 1};
  edition.tracks.resize(1);
  expectUncertain();
  local.resize(1);
  assert(CompareAlbumEdition(local, edition) == "All listed edition tracks are present locally.");
  puts("PASS exact release, disc/position and occurrence IDs; uncertain inputs never imply absence");
}

static void CheckPeekArtwork() {
  const auto folder = settings / "peek album";
  fs::create_directories(folder / "CD2");
  const std::string release = "b4bc2329-431d-4e10-a4c7-72d40da88348";
  const std::string other = "1d256d50-780c-4180-b47d-6bdca17b968b";
  const auto png = ReadFile("tests/inspector-still.png");
  const std::vector<uint8_t> bytes(png.begin(), png.end());
  Album art;
  CoverStatus status;
  assert(!DecodeAlbumCover(art, {}, status) && status == CoverStatus::Missing);
  art.coverCandidate = true;
  art.cover = {'G', 'I', 'F'};
  assert(!DecodeAlbumCover(art, {}, status) && status == CoverStatus::Unsupported);
  art.cover.assign(bytes.begin(), bytes.begin() + 8);
  assert(!DecodeAlbumCover(art, {}, status) && status == CoverStatus::Invalid);
  art.cover = bytes;
  art.cover[16] = 1;
  assert(!DecodeAlbumCover(art, {}, status) && status == CoverStatus::TooLarge);
  art.embeddedFallback = bytes;
  TransferControl stop;
  stop.proceed = [] { return false; };
  try {
    DecodeAlbumCover(art, stop, status);
    assert(false);
  } catch (const Cancelled &) {}
  assert(DecodeAlbumCover(art, {}, status) && status == CoverStatus::Found);
  assert(art.embeddedFallback == bytes);
  std::vector<MusicChoice> choices;
  for (int i = 1; i <= 12; ++i) {
    const fs::path path = (i < 7 ? folder : folder / "CD2") / (std::to_string(i) + ".mp3");
    std::ofstream(path) << "track " << i;
    struct stat file;
    assert(!lstat(path.c_str(), &file));
    choices.push_back({{path.string(), MusicFileStamp(file)}, {"Artist", "Track", "Album", i},
                       {release, "", 0, 0}});
  }
  SaveRecognizedMusic(choices);
  const auto album = ReadAlbum(folder.string());
  assert(album.tracks.size() == 12 && !album.coverCandidate);
  struct stat directory;
  assert(!lstat(folder.c_str(), &directory));
  bool edition = true;
  auto read = [&] {
    return ReadPeekCover(folder.string(), directory.st_dev, directory.st_ino, {}, edition);
  };
  assert(!read() && !edition); // Recognition alone must never supply or fetch an image.
  RememberEditionCover(folder.string(), release, album.tracks, album.embeddedCoverCandidate, bytes);
  assert(read() && edition); // Larger than the peek's eight embedded-art probes.
  const auto cover = folder / "COVER.PNG";
  std::ofstream(cover, std::ios::binary) << png;
  assert(read() && !edition); // Local wins even with a valid cached edition image.
  fs::remove(cover);
  std::ofstream newTrack(folder / "new.mp3");
  newTrack.close();
  assert(!read() && !edition);
  fs::remove(folder / "new.mp3");
  assert(read() && edition);
  auto changed = choices.front();
  changed.edition.releaseId = other;
  SaveRecognizedMusic({changed});
  assert(!read() && !edition);
  SaveRecognizedMusic({choices.front()});
  assert(read() && edition);
  std::ofstream(choices.front().source.path, std::ios::app) << "changed";
  assert(!read() && !edition);
  fs::rename(folder, settings / "previous folder");
  fs::create_directory(folder);
  bool rejected = false;
  try { read(); } catch (const std::runtime_error &) { rejected = true; }
  assert(rejected);
  puts("PASS offline peek: 12-track edition fallback, preferred sidecar, unknown file, changed release, changed source and replacement directory");
}

int main() {
  CheckEditionComparison();
  CheckLocalHealth();
  char scratch[] = "/tmp/listi-album-model-XXXXXX";
  assert(mkdtemp(scratch));
  settings = fs::canonical(scratch);
  BApplication app("application/x-vnd.Listi-AlbumModelTest");
  const auto folder = settings / "album";
  assert(fs::create_directory(folder));
  const auto first = folder / "Zulu Åsen.mp3";
  const auto middle = folder / "Middle.flac";
  const auto last = folder / "Alpha Blå.mp3";
  const auto unknown = folder / "Missing.mp3";
  for (const auto &file : {first, middle, last, unknown})
    std::ofstream(file) << "synthetic audio";
  fs::create_symlink(first, folder / "ignored.mp3");
  std::ofstream(folder / "not a track.ogg") << "a text file is not an Ogg stream";

  for (const auto &file : {first, middle}) {
    const bool firstTrack = file == first;
    BNode node(file.c_str());
    assert(node.InitCheck() == B_OK);
    WriteAttr(node, "Media:Title", firstTrack ? "BFS title" : "BFS second");
    WriteAttr(node, "Audio:Album", firstTrack ? "Other album" : "Release");
    const int32 year = 2004;
    const int64 duration = 3000000;
    assert(node.WriteAttr("Media:Year", B_INT32_TYPE, 0, &year, sizeof(year)) == sizeof(year));
    assert(node.WriteAttr("Media:Length", B_INT64_TYPE, 0, &duration, sizeof(duration)) == sizeof(duration));
    const int32 track = firstTrack ? 9 : 2;
    assert(node.WriteAttr("Audio:Track", B_INT32_TYPE, 0, &track, sizeof(track)) == sizeof(track));
  }

  const auto store = settings / "Listi_music_recognition";
  const auto before = ReadAlbum(folder.string());
  assert(before.tracks.size() == 4 && !fs::exists(store));
  const auto prior = std::find_if(before.tracks.begin(), before.tracks.end(), [&](const auto &track) {
    return track.source.path == first.string();
  });
  assert(prior != before.tracks.end() && prior->tags.title == "BFS title" &&
         prior->tags.album == "Other album" && prior->tags.track == 9);
  const auto sources = ExpandMusicSelection({first.string(), last.string()});
  SaveRecognizedMusic({{sources[0], {"Accepted artist", "Accepted title", "Release", 1}},
                       {sources[1], {"Accepted artist", "Third", "Release", 3}}});
  const std::string savedChoices = ReadFile(store);
  const auto album = ReadAlbum(folder.string());
  assert(album.tracks.size() == 4 && album.cover.empty() && !album.coverCandidate);
  { std::ofstream zero(folder / "cover.png"); }
  const auto unreadableCover = ReadAlbum(folder.string());
  assert(unreadableCover.coverCandidate && unreadableCover.cover.empty());
  const auto position = [&](const fs::path &path) {
    const auto item = std::find_if(album.tracks.begin(), album.tracks.end(), [&](const auto &track) {
      return track.source.path == path.string();
    });
    assert(item != album.tracks.end());
    return item;
  };
  const auto a = position(first), b = position(middle), c = position(last), d = position(unknown);
  assert(a < b && b < c && c < d);
  assert(a->tags.title == "Accepted title" && a->tags.album == "Release" && a->tags.track == 1);
  assert(a->tags.artist == "Accepted artist" && a->format == "MP3" && a->tags.year == 2004 && a->tags.durationMs == 3000);
  assert(b->tags.title == "BFS second" && b->tags.album == "Release" && b->tags.track == 2 &&
         b->format == "FLAC");
  assert(d->tags.title.empty() && d->tags.artist.empty() && d->tags.album.empty() &&
         !d->tags.track && !d->tags.disc && !d->tags.year && !d->tags.durationMs);

  const auto playlist = settings / "selected.m3u8";
  const std::vector<AlbumTrack> selected{*a, *c};
  ExportAlbumPlaylist(selected, playlist.string());
  const auto contents = ReadFile(playlist);
  assert(contents == "#EXTM3U\n" + first.string() + "\n" + last.string() + "\n");

  bool collision = false;
  try {
    ExportAlbumPlaylist({*b}, playlist.string());
  } catch (const std::runtime_error &) {
    collision = true;
  }
  assert(collision && ReadFile(playlist) == contents);

  // Replace the last selected track at the same name after reading the album.
  fs::rename(last, settings / "old.mp3");
  std::ofstream(last) << "synthetic audio";
  const auto stale = settings / "stale.m3u8";
  bool changed = false;
  try {
    ExportAlbumPlaylist(selected, stale.string());
  } catch (const std::runtime_error &) {
    changed = true;
  }
  assert(changed && !fs::exists(stale));
  assert(ReadFile(playlist) == contents && ReadFile(store) == savedChoices);
  assert(ReadFile(first) == "synthetic audio" && ReadFile(settings / "old.mp3") == "synthetic audio");

  const auto multiline = folder / "not\none.mp3";
  std::ofstream(multiline) << "synthetic audio";
  const auto bad = ExpandMusicSelection({multiline.string()});
  bool unrepresentable = false;
  try {
    ExportAlbumPlaylist({{bad.front(), {}, "MP3"}}, stale.string());
  } catch (const std::runtime_error &) {
    unrepresentable = true;
  }
  assert(unrepresentable && !fs::exists(stale));
  CheckPeekArtwork();
  fs::remove_all(settings);
  puts("PASS local album artist, disc number gaps, unknown fields and cover checks");
  puts("PASS album metadata precedence, missing metadata, track order, selection export, no-clobber and stale source");
}
