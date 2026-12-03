// SPDX-License-Identifier: MIT
#include "AudioMetadataInternal.h"
#include <functional>

namespace Listi::AudioReader {
namespace {
using FrameVisitor = std::function<void(std::string_view, Region)>;
void Frames(Region tag, int version, const FrameVisitor &visit) {
  uint8_t header[10];
  uint64_t pos = 0;
  for (size_t i = 0; i < MaxChapters && tag.Read(pos, header, 10); ++i) {
    if (!header[0])
      return;
    uint64_t n = 0;
    for (size_t j = 4; j < 8; ++j) {
      if (version == 4 && header[j] > 127)
        return;
      n = (n << (version == 4 ? 7 : 8)) | header[j];
    }
    pos += 10;
    if (!tag.Has(pos, n))
      return;
    if (!header[9])
      visit({reinterpret_cast<const char *>(header), 4}, tag.Slice(pos, n));
    pos += n;
  }
}
void Id3Chapter(Region frame, int version, AudioMetadata &info) {
  // NUL-terminated element ID, times in ms, and two byte offsets precede subframes.
  uint8_t prefix[256];
  const size_t available = std::min<uint64_t>(sizeof(prefix), frame.size);
  if (!frame.Read(0, prefix, available))
    return;
  const size_t id = std::find(prefix, prefix + available, 0) - prefix;
  if (id == available || !frame.Has(id + 1, 16))
    return;
  uint8_t bounds[8];
  if (!frame.Read(id + 1, bounds, 8))
    return;
  const auto start = BE(bounds, 4), end = BE(bounds + 4, 4);
  if (start >= end)
    return;
  AudioChapter chapter{int64_t(start), {}};
  size_t pos = id + 17;
  Frames(frame.Slice(pos, frame.size - pos), version,
         [&](std::string_view name, Region sub) {
           if (name != "TIT2" || !chapter.title.empty())
             return;
           auto data = sub.Load(MaxText);
           if (!data.empty()) {
             const auto text =
                 DecodeID3Text({reinterpret_cast<const char *>(data.data() + 1),
                                data.size() - 1},
                               data[0]);
             chapter.title = Text(
                 reinterpret_cast<const uint8_t *>(text.data()), text.size());
           }
         });
  info.chapters.push_back(std::move(chapter));
}
void UserText(Region frame, AudioMetadata &info) {
  auto data = frame.Load(MaxText);
  if (data.size() < 3)
    return;
  // Explicit user-defined author/show tags in UTF-8 or Latin-1 (not track
  // composer/performer fields) are preferable to guessing from album artist.
  if (data[0] != 0 && data[0] != 3)
    return;
  const auto sep = std::find(data.begin() + 1, data.end(), 0);
  if (sep == data.end())
    return;
  std::string key(data.begin() + 1, sep);
  for (char &c : key)
    if (c >= 'a' && c <= 'z')
      c -= 32;
  if (key != "AUTHOR" && key != "SHOW" && key != "PODCASTSHOW" &&
      key != "PODCASTTITLE")
    return;
  const size_t pos = size_t(sep - data.begin()) + 1;
  const auto value = DecodeID3Text(
      {reinterpret_cast<const char *>(data.data() + pos), data.size() - pos},
      data[0]);
  Field(info, key,
        Text(reinterpret_cast<const uint8_t *>(value.data()), value.size()));
}

}
void LegacyChapters(Region file, uint64_t start, AudioMetadata &info) {
  if (info.format == "FLAC") {
    uint64_t pos = start + 4;
    uint8_t header[4];
    for (unsigned i = 0; i < 1024 && file.Read(pos, header, 4); ++i) {
      const size_t size = BE(header + 1, 3);
      pos += 4;
      if (!file.Has(pos, size))
        return;
      if ((header[0] & 127) == 4) {
        auto fields = file.Slice(pos, size).Load(12 << 20);
        Comments(fields, 0, info, false);
        return;
      }
      if (header[0] & 128)
        return;
      pos += size;
    }
    return;
  }
  if (!start)
    return;
  uint8_t h[10];
  if (!file.Read(0, h, 10) || (h[3] != 3 && h[3] != 4) || (h[5] & 0xc0))
    return;
  // Most chaptered ID3 files have no unsynchronisation or extended header;
  // leave unsupported representations unknown rather than reporting wrong times.
  uint64_t end = start - ((h[3] == 4 && (h[5] & 16)) ? 10 : 0);
  if (end < 10 || end > file.size)
    return;
  Frames(file.Slice(10, end - 10), h[3],
         [&](std::string_view name, Region frame) {
           if (name == "CHAP")
             Id3Chapter(frame, h[3], info);
           else if (name == "TXXX")
             UserText(frame, info);
         });
  std::sort(info.chapters.begin(), info.chapters.end(),
            [](const auto &a, const auto &b) { return a.startMs < b.startMs; });
  if (std::adjacent_find(info.chapters.begin(), info.chapters.end(),
                         [](const auto &a, const auto &b) {
                           return a.startMs == b.startMs;
                         }) != info.chapters.end())
    info.chapters.clear();
}
}
