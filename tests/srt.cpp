// SPDX-License-Identifier: MIT
#include "Subtitles.h"
#include <cassert>
#include <fstream>
#include <stdexcept>
#include <sys/stat.h>
#include <unistd.h>
using namespace Listi;
template<class F> void Reject(F operation) {
  try { operation(); }
  catch (const std::runtime_error&) { return; }
  assert(false);
}
int main(int argc, char** argv) {
  const std::string time = "1\r\n00:00:01,002 --> 00:00:02,100\r\n";
  auto cues = ParseSrt("\xef\xbb\xbf" + time + "æøå\r\nAndre linje\r\n\r\n"
    "2\n00:00:03,000 --> 00:00:04,000\nSlutt");
  assert(SubtitleAt(cues, 1001).empty());
  assert(SubtitleAt(cues, 1002) == "æøå\nAndre linje");
  assert(SubtitleAt(cues, 2100).empty());
  assert(SubtitleAt(cues, 3000) == "Slutt");
  assert(SubtitleAt(cues, 4000).empty());
  assert(SubtitleAt(cues, 2099) == "æøå\nAndre linje");
  assert(SubtitleAt(ParseSrt(time + "\x93\xe6\xf8\xe5\x94"), 1500) == "“æøå”");
  assert(SubtitleAt(ParseSrt(time + "æøå"), 1500) == "æøå");
  for (const auto& bad : std::vector<std::string>{"", "1", time, time+"\x81",
       time+std::string("a\0b",3), "\xef\xbb\xbf"+time+"\xe6", time+std::string(4097,'a'),
       "00:60:00,000 --> 01:00:00,001\nx", "00:00:00,500 --> 00:00:00,500\nx",
       "00:00:00,050 --> 00:00:00,010\nx", time+"ok\n\nbad",std::string(2097153,'a')})
    Reject([&] { ParseSrt(bad); });
  if (argc == 2) {
    const std::string base = std::string(argv[1]) + "/film.en";
    assert(MatchingSrt(base+".mkv").empty());
    std::ofstream(base+".Srt") << time << "æøå";
    assert(MatchingSrt(base+".mkv") == base+".Srt");
    assert(LoadSrt(base+".Srt").at(0).text == "æøå");
    std::ofstream(base+".srt") << "bad";
    assert(MatchingSrt(base+".mkv").empty());
    Reject([&]{ LoadSrt(base+".srt"); });
    assert(!symlink((base+".Srt").c_str(), (base+"-link.srt").c_str()));
    Reject([&]{ LoadSrt(base+"-link.srt"); });
    assert(!mkfifo((base+"-fifo.srt").c_str(),0600));
    Reject([&]{ LoadSrt(base+"-fifo.srt"); });
  }
}
