// SPDX-License-Identifier: MIT
#include "SubtitleDownload.h"
#include <iostream>
#include <stdexcept>

using namespace Listi;
namespace {
template<typename Call> void Reject(Call call) {
  try { call(); }
  catch (const std::runtime_error&) { return; }
  throw std::logic_error("Invalid input accepted");
}
}

int main() {
  if (SubtitleLeaf("Island.S01E02.mp4", "EN-us") != "Island.S01E02.en-us.vtt" ||
      SubtitleLeaf("No extension", "no") != "No extension.no.vtt")
    return 1;
  for (auto invalid : {"", "e", "../en", "en/US", "en-../", "en_us", "x1", "en\n"})
    Reject([&] { SubtitleLeaf("Island.mp4", invalid); });
  for (auto invalid : {"", ".", "..", "folder/Island.mp4", "x\ny"})
    Reject([&] { SubtitleLeaf(invalid, "en"); });
  const std::string header = "WEBVTT\n\n";
  const std::string cue = "00:00:01.005 --> 00:00:02.000";
  ValidateSubtitleVtt(header + "NOTE Source: original subtitles\n\n1\n" + cue +
                      "\nTakk.\nTo linjer.\n\n01:10.000 --> 01:12.050\nNeste.\n");
  ValidateSubtitleVtt("\xef\xbb\xbfWEBVTT\r\n\r\n" + cue + "\r\nText\r\n");
  for (auto invalid : {"", "<html>Access Denied</html>", "WEBVTT\n\n", "WEBVTT\n\nNOTE credit\n"})
    Reject([&] { ValidateSubtitleVtt(invalid); });
  for (auto timing : {"00:61:10.000 --> 01:02:00.000", "00:01.00 --> 00:02.000",
                      "00:01.000 --> 00:01.000", "00:02.000 --> 00:01.000",
                      "0:1 --> 0:2", "00:00:01.250 -> 00:00:02.000"})
    Reject([&] { ValidateSubtitleVtt(header + timing + "\nLine"); });
  for (auto payload : {"", " \t", "\x01", "\xff", "one\n00:02.000 --> 00:03.000\ntwo"})
    Reject([&] { ValidateSubtitleVtt(header + cue + "\n" + payload); });
  Reject([&] { ValidateSubtitleVtt(header + cue + "\nfirst\n\n00:00.500 --> 00:01.000\nearlier"); });
  Reject([&] { ValidateSubtitleVtt(header + cue + "\n" + std::string(1024 * 1024, 'a')); });
  std::cout << "Validated WebVTT cues, timing, UTF-8, limits and sidecar names.\n";
}
