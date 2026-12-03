// SPDX-License-Identifier: MIT
#include "SubtitleDownload.h"
#include "DirectoryFinalization.h"
#include "ExclusiveFileOutput.h"
#include "PlainUtf8.h"
#include "VirtualFile.h"
#include <filesystem>
#include <fcntl.h>
#include <stdexcept>
#include <string_view>

namespace Listi {
namespace {
using View = std::string_view;
constexpr size_t maxBytes = 1024 * 1024;

[[noreturn]] void BadVtt() {
  throw std::runtime_error("The response is not supported timed WebVTT text.");
}

unsigned Number(View digits, size_t min, size_t max) {
  if (digits.size() < min || digits.size() > max) BadVtt();
  unsigned value = 0;
  for (char c : digits) {
    if (c < '0' || c > '9') BadVtt();
    value = 10 * value + (c - '0');
  }
  return value;
}

uint64_t Timestamp(View time) {
  // WebVTT permits MM:SS.mmm or HH:MM:SS.mmm.
  auto colon = time.find(':');
  if (colon == View::npos) BadVtt();
  uint64_t hours = 0;
  if (time.find(':', colon + 1) != View::npos) {
    hours = Number(time.substr(0, colon), 2, 6);
    time.remove_prefix(colon + 1);
  }
  if (time.size() != 9 || time[2] != ':' || time[5] != '.') BadVtt();
  const auto minutes = Number(time.substr(0, 2), 2, 2);
  const auto seconds = Number(time.substr(3, 2), 2, 2);
  if (minutes >= 60 || seconds >= 60) BadVtt();
  return ((hours * 60 + minutes) * 60 + seconds) * 1000 + Number(time.substr(6), 3, 3);
}

View Line(View& text) {
  const auto pos = text.find('\n');
  View line = text.substr(0, pos);
  text.remove_prefix(pos == View::npos ? text.size() : pos + 1);
  if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
  if (line.size() > 16384 || line.find('\r') != View::npos) BadVtt();
  return line;
}
}

std::string SubtitleLanguage(const std::string& language) {
  // Restrict this filename component to a language and optional regional code.
  std::string code = language;
  for (char& c : code)
    if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
  const auto dash = code.find('-');
  const auto base = code.substr(0, dash);
  const auto letters = [](const std::string& s) {
    return s.find_first_not_of("abcdefghijklmnopqrstuvwxyz") == std::string::npos;
  };
  if (base.size() < 2 || base.size() > 3 || !letters(base) ||
      (dash != std::string::npos && (code.size() != dash + 3 || !letters(code.substr(dash + 1)))))
    throw std::runtime_error("Enter a language code such as en, no or en-us.");
  return code;
}

std::string SubtitleLeaf(const std::string& leaf, const std::string& language) {
  const std::filesystem::path path(leaf);
  if (!ValidPlainUtf8(leaf) || leaf.find_first_of("/\\\r\n\t") != std::string::npos ||
      leaf.empty() || leaf == "." || leaf == "..")
    throw std::runtime_error("Invalid local video name.");
  return path.stem().string() + "." + SubtitleLanguage(language) + ".vtt";
}

void ValidateSubtitleVtt(const std::string& vtt) {
  if (vtt.size() > maxBytes || !ValidPlainUtf8(vtt)) BadVtt();
  View text(vtt);
  if (text.substr(0, 3) == "\xef\xbb\xbf") text.remove_prefix(3);
  if (Line(text) != "WEBVTT" || !Line(text).empty()) BadVtt();
  size_t cues = 0;
  uint64_t previousStart = 0;
  while (!text.empty()) {
    auto line = Line(text);
    if (line.empty()) continue;
    if (line == "NOTE" || line.substr(0, 5) == "NOTE ") {
      while (!text.empty() && !Line(text).empty()) {}
      continue;
    }
    constexpr View arrow = " --> ";
    if (line.find(arrow) == View::npos) line = Line(text); // Optional cue ID.
    const auto pos = line.find(arrow);
    if (pos == View::npos) BadVtt();
    const auto start = Timestamp(line.substr(0, pos));
    const auto end = Timestamp(line.substr(pos + arrow.size()));
    if (end <= start || start < previousStart) BadVtt();
    previousStart = start;
    bool hasText = false;
    while (!text.empty()) {
      const auto payload = Line(text);
      if (payload.empty()) break;
      if (payload.find("-->") != View::npos) BadVtt();
      hasText |= payload.find_first_not_of(" \t") != View::npos;
    }
    if (!hasText) BadVtt();
    ++cues;
  }
  if (!cues) BadVtt();
}

void SaveSubtitle(const std::string& videoPath, const struct stat& video, const struct stat& parent,
                  const std::string& language, const std::string& vtt) {
  ValidateSubtitleVtt(vtt);
  const std::filesystem::path path(videoPath);
  const auto leaf = path.filename().string();
  const auto output = SubtitleLeaf(leaf, language);
  PinnedDirectory folder(path.parent_path(), parent.st_dev, parent.st_ino);
  const auto verify = [&] {
    struct stat now{};
    folder.Verify();
    if (fstatat(folder.Descriptor(), leaf.c_str(), &now, AT_SYMLINK_NOFOLLOW) ||
        !S_ISREG(now.st_mode) || !SameLocalRevision(video, now))
      throw std::runtime_error("The selected video changed. Select it again.");
  };
  verify();
  SaveExclusiveFile(folder.Descriptor(), output, 0644, [&](int fd) {
    verify();
    WriteOutputBytes(fd, vtt.data(), vtt.size());
  }, verify);
}
}
