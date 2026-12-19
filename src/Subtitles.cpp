// SPDX-License-Identifier: MIT
#include "Subtitles.h"
#include "TextEncoding.h"
#include "PlainUtf8.h"
#include <strings.h>
#include <algorithm>
#include <fcntl.h>
#include <sstream>
#include <stdexcept>
#include <sys/stat.h>
#include <unistd.h>

namespace Listi {
namespace {
constexpr size_t maxBytes = 2 * 1024 * 1024;
void Require(bool valid) {
  if (!valid) throw std::runtime_error("Invalid or unreadable SRT");
}

int64_t Timestamp(std::string_view s) {
  Require(s.size() == 12 && s[2] == ':' && s[5] == ':' && (s[8] == ',' || s[8] == '.'));
  auto number = [&](size_t offset, size_t digits) {
    int value = 0;
    for (char c : s.substr(offset, digits)) {
      Require(c >= '0' && c <= '9');
      value = value * 10 + c - '0';
    }
    return value;
  };
  int hours = number(0, 2), minutes = number(3, 2), seconds = number(6, 2);
  Require(minutes < 60 && seconds < 60);
  return ((hours * 60 + minutes) * 60 + seconds) * 1000 + number(9, 3);
}

std::string_view Trim(std::string_view line) {
  const auto begin = line.find_first_not_of(" \t\r");
  if (begin == line.npos) return {};
  return line.substr(begin, line.find_last_not_of(" \t\r") - begin + 1);
}
}

Subtitles ParseSrt(std::string_view bytes) {
  Require(bytes.size() <= maxBytes);
  const bool bom = bytes.substr(0, 3) == "\xef\xbb\xbf";
  if (bom) bytes.remove_prefix(3);
  std::string converted;
  if (!ValidPlainUtf8(bytes)) {
    Require(!bom);
    converted = Windows1252ToUtf8(bytes);
    Require(ValidPlainUtf8(converted));
    bytes = converted;
  }
  std::istringstream input{std::string(bytes)};
  Subtitles cues;
  std::string line;
  while (std::getline(input, line)) {
    auto header = Trim(line);
    if (header.empty()) continue;
    if (header.find_first_not_of("0123456789") == header.npos) {
      Require(bool(std::getline(input, line)));
      header = Trim(line);
    }
    auto arrow = header.find("-->");
    Require(arrow != header.npos);
    SubtitleCue cue{Timestamp(Trim(header.substr(0, arrow))),
                    Timestamp(Trim(header.substr(arrow + 3))), {}};
    Require(cue.start < cue.end && cues.size() < 30000);
    while (std::getline(input, line)) {
      auto text = Trim(line);
      if (text.empty()) break;
      Require(text.find('\r') == text.npos);
      Require(text.find("-->") == text.npos);
      if (!cue.text.empty()) cue.text += '\n';
      cue.text.append(text);
      Require(cue.text.size() <= 4096);
    }
    Require(!cue.text.empty());
    cues.push_back(std::move(cue));
  }
  Require(!cues.empty());
  std::stable_sort(cues.begin(), cues.end(), [](const auto& a, const auto& b) {
    return a.start < b.start;
  });
  return cues;
}

// A new cue supersedes the preceding cue, including on backward seeks.
std::string_view SubtitleAt(const Subtitles& cues, int64_t positionMs) {
  auto it = std::upper_bound(cues.begin(), cues.end(), positionMs,
    [](int64_t pos, const SubtitleCue& cue) { return pos < cue.start; });
  if (it == cues.begin() || positionMs >= (--it)->end) return {};
  return it->text;
}

std::string MatchingSrt(const std::string& movie) {
  const auto dot = movie.rfind('.');
  if (dot == movie.npos || dot <= movie.rfind('/') + 1) return {};
  std::string match;
  for (auto suffix : {"srt", "srT", "sRt", "sRT", "Srt", "SrT", "SRt", "SRT"}) {
    auto path = movie.substr(0, dot + 1) + suffix;
    struct stat st{};
    if (lstat(path.c_str(), &st) != 0 || !S_ISREG(st.st_mode)) continue;
    if (!match.empty()) return {};
    match = path;
  }
  return match;
}

Subtitles LoadSrt(const std::string& path) {
  Require(path.size() > 4 && path.find('\0') == path.npos &&
          strcasecmp(path.c_str() + path.size() - 4, ".srt") == 0);
  struct stat st{};
  Require(lstat(path.c_str(), &st) == 0 && S_ISREG(st.st_mode));
  struct File {
    int fd;
    ~File() { if (fd >= 0) close(fd); }
  } file{open(path.c_str(), O_RDONLY | O_NONBLOCK | O_NOFOLLOW)};
  struct stat actual{};
  Require(file.fd >= 0 && fstat(file.fd, &actual) == 0 && S_ISREG(actual.st_mode)
          && actual.st_dev == st.st_dev && actual.st_ino == st.st_ino
          && actual.st_size > 0 && actual.st_size <= int64_t(maxBytes));
  std::string bytes(actual.st_size, '\0');
  for (size_t n = 0; n < bytes.size();) {
    ssize_t count = read(file.fd, bytes.data() + n, bytes.size() - n);
    Require(count > 0);
    n += count;
  }
  char extra;
  Require(read(file.fd, &extra, 1) == 0);
  return ParseSrt(bytes);
}
}
