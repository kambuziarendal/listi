// SPDX-License-Identifier: MIT
#pragma once
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace Listi {
struct SubtitleCue {
  int64_t start, end;
  std::string text;
};
using Subtitles = std::vector<SubtitleCue>;
Subtitles ParseSrt(std::string_view bytes);
std::string_view SubtitleAt(const Subtitles& cues, int64_t positionMs);
std::string MatchingSrt(const std::string& movie);
Subtitles LoadSrt(const std::string& path);
}
