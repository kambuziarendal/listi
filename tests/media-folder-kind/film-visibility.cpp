// SPDX-License-Identifier: MIT
#include "FilmVisibility.h"
#include "Subtitles.h"
#include <cassert>
#include <iostream>
#include <vector>

using namespace Listi;

int main(int argc, char **argv) {
  assert(argc == 2);
  using Kind = LocalMediaKind;
  struct Row {
    std::string leaf;
    bool directory;
    Kind kind;
  };
  // Model completed probes: an audio-only MP4 is not a film and a video
  // need not have a recognized extension. Thumbnail failures do not reclassify it.
  const std::vector<Row> rows = {
      {"colors.mkv", false, Kind::Video}, {"colors.Srt", false, Kind::Other},
      {"colors.sub", false, Kind::Other}, {"colors.idx", false, Kind::Other},
      {"colors.nfo", false, Kind::Other}, {"cover.jpg", false, Kind::Other},
      {"Extras.srt", true, Kind::Other}, {"tone.mp4", false, Kind::Audio},
      {"notes.mkv", false, Kind::Other}, {"video.bin", false, Kind::Video}};
  const std::vector<std::string> films = {"colors.mkv", "Extras.srt", "video.bin"};
  std::vector<std::string> all;
  for (const auto &row : rows) all.push_back(row.leaf);
  assert(VisibleInFilm(true, Kind::Other));
  assert(VisibleInFilm(false, Kind::Video));
  assert(!VisibleInFilm(false, Kind::Audio) && !VisibleInFilm(false, Kind::Other));
  for (auto mode : {FilmVisibility::VideosOnly, FilmVisibility::AllFiles, FilmVisibility::VideosOnly}) {
    std::vector<std::string> shown;
    for (const auto &row : rows)
      if (VisibleInFilm(row.directory, row.kind, mode)) shown.push_back(row.leaf);
    assert(shown == (mode == FilmVisibility::AllFiles ? all : films));
    const std::string folder = argv[1];
    const auto match = MatchingSrt(folder + "/colors.mkv");
    assert(match == folder + "/colors.Srt");
    assert(SubtitleAt(LoadSrt(match), 1500) == "Rød, grønn, blå");
  }
  std::cout << "PASS Film visibility, reversible view and independent SRT lookup\n";
}
