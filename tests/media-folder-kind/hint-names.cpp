// SPDX-License-Identifier: MIT
#include "MediaFolderHint.h"
#include <iostream>

using namespace Listi;
using Kind = MediaFolderKind;
int main() {
  const auto expect = [](Kind kind, std::vector<std::string> leaves) {
    for (int direction = 0; direction < 2; ++direction) {
      if (SuggestMediaFolderKind(leaves) != kind) {
        std::cerr << "Unexpected suggestion for";
        for (const auto &name : leaves) std::cerr << " [" << name << "]";
        std::cerr << '\n';
        std::exit(1);
      }
      std::reverse(leaves.begin(), leaves.end());
    }
  };
  expect(Kind::Music, {"01.flac", "02.mp3", "03.M4A", "04.wav"});
  expect(Kind::Movies, {"One.mp4", "One.en.srt", "Two.mkv", "Two.vtt"});
  expect(Kind::Series, {"Harbour.S01E01.mp4", "Harbour.S01E02.mkv", "Harbour.S01E02.en.srt"});
  expect(Kind::None, {"Harbour.S01E01.mp4", "Harbour.S01E01.mkv"});
  expect(Kind::None, {"Wind.S01E01.mp4", "Rain.S01E02.mkv"});
  expect(Kind::None, {"One.mp4", "Two.srt"});
  expect(Kind::None, {"One.mp4", "One.en.mkv", "One.en.srt"});
  expect(Kind::None, {"One.mp4", "One.srt", ".notes"});
  expect(Kind::None, {"One.mp4", "One.srt", "music.mp3"});
  expect(Kind::None, {"One.mp4", "Two.mov"});
  expect(Kind::None, {"IMG_4050.mp4", "IMG_4050.en.srt"});
  expect(Kind::None, {"Kitchen take 3.mkv", "Kitchen take 3.srt"});
  std::cout << "PASS conservative media suggestions in either listing order\n";
}
