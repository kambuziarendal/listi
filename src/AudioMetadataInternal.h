// SPDX-License-Identifier: MIT
#pragma once

#include "AudioMetadata.h"
#include <algorithm>
#include <cerrno>
#include <cstring>
#include <limits>
#include <string_view>
#include <unistd.h>

namespace Listi {
// Decode one bounded ID3 text field using its frame encoding byte.
std::string DecodeID3Text(std::string_view payload, uint8_t encoding);
}

namespace Listi::AudioReader {
using Bytes = std::vector<uint8_t>;
constexpr size_t MaxText = 16384;
constexpr size_t MaxCover = 8 << 20;
constexpr size_t MaxChapters = 4096;

// Every offset is relative to an already bounded slice; never mmap the audio.
struct Region {
  int fd;
  uint64_t offset, size;
  bool Has(uint64_t at, uint64_t bytes) const {
    return at <= size && bytes <= size - at;
  }
  Region Slice(uint64_t at, uint64_t length) const {
    return {fd, offset + at, length};
  }
  bool Read(uint64_t at, void *target, size_t length) const {
    if (!Has(at, length))
      return false;
    auto *out = static_cast<uint8_t *>(target);
    while (length) {
      const ssize_t n = pread(fd, out, length, off_t(offset + at));
      if (n < 0 && errno == EINTR) continue;
      if (n <= 0)
        return false;
      out += n;
      at += n;
      length -= n;
    }
    return true;
  }
  Bytes Load(size_t limit) const {
    if (size > limit)
      return {};
    Bytes bytes(size);
    return Read(0, bytes.data(), bytes.size()) ? bytes : Bytes{};
  }
};
inline uint32_t LE(const uint8_t *p) {
  return uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 |
         uint32_t(p[3]) << 24;
}
inline uint64_t BE(const uint8_t *p, size_t n) {
  uint64_t result = 0;
  for (size_t i = 0; i < n; ++i)
    result = (result << 8) | p[i];
  return result;
}
inline int64_t Milliseconds(uint64_t ticks, uint32_t scale) {
  if (!scale || ticks / scale > uint64_t(INT64_MAX / 1000 - 1))
    return 0;
  return int64_t(ticks / scale * 1000 + ticks % scale * 1000 / scale);
}
std::string Text(const uint8_t *data, size_t size);
void Field(AudioMetadata &info, std::string_view key, std::string value);
void Comments(const Bytes &packet, size_t pos, AudioMetadata &info,
              bool artwork);
uint64_t AfterId3(Region file);
struct FlacStatus {
  bool complete = false;
  bool largePicture = false;
};
MusicTags ReadFlacAlbum(const std::string &path, const struct stat &expected,
                        bool &pictureSeen, FlacStatus &status);
void LegacyChapters(Region file, uint64_t audioStart, AudioMetadata &info);
void Ogg(Region file, AudioMetadata &info, bool artwork);
void Mp4(Region file, AudioMetadata &info, bool artwork);
}
