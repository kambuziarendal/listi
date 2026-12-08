// SPDX-License-Identifier: MIT
#include "AudioMetadataInternal.h"
#include <charconv>
#include <map>

namespace Listi::AudioReader {
namespace {
constexpr size_t MaxPacket = MaxCover * 4 / 3 + 128 * 1024;

Bytes DecodeCover(std::string_view text) {
  // RFC 4648: Vorbis METADATA_BLOCK_PICTURE contains a FLAC picture structure.
  if (text.size() % 4 || text.size() > MaxPacket)
    return {};
  Bytes out;
  out.reserve(text.size() / 4 * 3);
  unsigned buffer = 0, bits = 0;
  for (size_t i = 0; i < text.size(); ++i) {
    unsigned char c = text[i];
    if (c == '=') {
      if (i < text.size() - 2 ||
          text.find_first_not_of('=', i) != std::string_view::npos)
        return {};
      break;
    }
    const int n = c >= 'A' && c <= 'Z'   ? c - 'A'
                  : c >= 'a' && c <= 'z' ? c - 'a' + 26
                  : c >= '0' && c <= '9' ? c - '0' + 52
                  : c == '+'             ? 62
                  : c == '/'             ? 63
                                         : -1;
    if (n < 0)
      return {};
    buffer = (buffer << 6) | unsigned(n);
    bits += 6;
    if (bits >= 8) {
      bits -= 8;
      out.push_back(uint8_t(buffer >> bits));
    }
  }
  return out;
}

void Picture(std::string_view encoded, AudioMetadata &info, bool &front) {
  auto bytes = DecodeCover(encoded);
  if (bytes.size() < 32)
    return;
  const unsigned type = BE(&bytes[0], 4), mimeSize = BE(&bytes[4], 4);
  if (mimeSize > 64 || mimeSize < 7 || mimeSize > bytes.size() - 12 ||
      memcmp(&bytes[8], "image/", 6))
    return;
  size_t pos = 8 + mimeSize;
  const size_t desc = BE(&bytes[pos], 4);
  pos += 4;
  if (desc > bytes.size() - pos || bytes.size() - pos - desc < 20)
    return;
  pos += desc + 16;
  const size_t length = BE(&bytes[pos], 4);
  pos += 4;
  if (!length || length > MaxCover || length != bytes.size() - pos ||
      (type != 3 && !info.tags.cover.empty()))
    return;
  info.tags.cover.assign(bytes.begin() + pos, bytes.end());
  front = type == 3;
}

int64_t ChapterTime(std::string_view s) {
  // Xiph chapter comments use HH:MM:SS.mmm.
  const auto colon = s.find(':');
  if (colon == std::string_view::npos || colon < 1 || s.size() != colon + 10 ||
      s[colon + 3] != ':' || s[colon + 6] != '.')
    return -1;
  auto number = [&](size_t begin, size_t end) {
    int n = 0;
    const auto parsed = std::from_chars(s.data() + begin, s.data() + end, n);
    return parsed.ec == std::errc() && parsed.ptr == s.data() + end && n >= 0
               ? n
               : -1;
  };
  int h = number(0, colon), m = number(colon + 1, colon + 3),
      sec = number(colon + 4, colon + 6), ms = number(colon + 7, s.size());
  if (h < 0 || m < 0 || m > 59 || sec < 0 || sec > 59 || ms < 0)
    return -1;
  return ((int64_t(h) * 60 + m) * 60 + sec) * 1000 + ms;
}
}

void Comments(const Bytes &packet, size_t pos, AudioMetadata &info,
              bool artwork) {
  auto integer = [&](uint32_t &n) {
    if (packet.size() - pos < 4)
      return false;
    n = LE(&packet[pos]);
    pos += 4;
    return true;
  };
  uint32_t n;
  if (!integer(n) || n > packet.size() - pos)
    return;
  pos += n;
  uint32_t count;
  if (!integer(count) || count > 65536)
    return;
  std::map<std::string, AudioChapter> chapters;
  bool front = false;
  for (unsigned i = 0; i < count; ++i) {
    if (!integer(n) || n > packet.size() - pos)
      return;
    std::string_view field(reinterpret_cast<const char *>(packet.data() + pos),
                           n);
    pos += n;
    const auto equals = field.find('=');
    if (equals > 64)
      continue;
    std::string key(field.substr(0, equals));
    for (auto &c : key)
      if (c >= 'a' && c <= 'z')
        c -= 32;
    field.remove_prefix(equals + 1);
    if (key == "METADATA_BLOCK_PICTURE") {
      info.pictureSeen = true;
      if (artwork && !front)
        Picture(field, info, front);
    } else if (key.size() >= 10 && key.compare(0, 7, "CHAPTER") == 0 &&
               key.find_first_not_of("0123456789", 7) >= 10 &&
               (key.size() == 10 || key.substr(10) == "NAME")) {
      auto [it, added] =
          chapters.emplace(key.substr(7, 3), AudioChapter{-1, {}});
      if (key.size() == 10)
        it->second.startMs = ChapterTime(field);
      else
        it->second.title =
            Text(reinterpret_cast<const uint8_t *>(field.data()), field.size());
    } else
      Field(
          info, key,
          Text(reinterpret_cast<const uint8_t *>(field.data()), field.size()));
  }
  for (auto &item : chapters)
    if (item.second.startMs >= 0 &&
        (info.chapters.empty() ||
         item.second.startMs > info.chapters.back().startMs))
      info.chapters.push_back(std::move(item.second));
}

namespace {
void Duration(Region file, uint32_t serial, uint32_t rate, uint32_t preSkip,
              AudioMetadata &info) {
  // An Ogg page is at most 65307 bytes; inspect just the final page, not hours of audio.
  const auto size = std::min<uint64_t>(file.size, 65307);
  auto tail = file.Slice(file.size - size, size).Load(65307);
  for (size_t p = 0; p + 27 <= tail.size(); ++p) {
    auto *h = tail.data() + p;
    if (memcmp(h, "OggS\0", 5) || !(h[5] & 4) || LE(h + 14) != serial)
      continue;
    const size_t laces = h[26];
    if (tail.size() - p < 27 + laces)
      continue;
    size_t length = 27 + laces;
    for (size_t i = 0; i < laces; ++i)
      length += h[27 + i];
    if (length != tail.size() - p)
      continue;
    const uint64_t granule = (uint64_t(LE(h + 10)) << 32) | LE(h + 6);
    if (granule > preSkip && granule <= uint64_t(INT64_MAX)) {
      info.playableFrames = granule - preSkip;
      info.playableRate = rate;
      info.tags.durationMs = Milliseconds(granule - preSkip, rate);
    }
    return;
  }
}
}

void Ogg(Region file, AudioMetadata &info, bool artwork) {
  uint64_t pos = 0;
  uint32_t serial = 0, seq = 0, rate = 0, preSkip = 0;
  bool chosen = false, opus = false;
  Bytes packet;
  for (unsigned pages = 0; pages < 2048 && pos < file.size; ++pages) {
    uint8_t h[27], lace[255];
    if (!file.Read(pos, h, 27) || memcmp(h, "OggS\0", 5) ||
        !file.Read(pos + 27, lace, h[26]))
      return;
    const uint32_t stream = LE(h + 14);
    pos += 27 + h[26];
    size_t length = 0;
    for (unsigned i = 0; i < h[26]; ++i)
      length += lace[i];
    if (!file.Has(pos, length))
      return;
    if (!chosen) {
      uint8_t id[30];
      if (!(h[5] & 2) || length < 19 ||
          !file.Read(pos, id, std::min<size_t>(sizeof(id), length))) {
        pos += length;
        continue;
      }
      opus = !memcmp(id, "OpusHead", 8) && id[8] < 16 && id[9] > 0;
      if (opus) {
        rate = 48000;
        preSkip = id[10] | (unsigned(id[11]) << 8);
      } else if (length >= 30 && !memcmp(id, "\1vorbis", 7) && !LE(id + 7) &&
                 id[11] > 0)
        rate = LE(id + 12);
      if (!rate) {
        pos += length;
        continue;
      }
      serial = stream;
      seq = LE(h + 18) + 1;
      chosen = true;
      info.valid = true;
      info.format = opus ? "Ogg Opus" : "Ogg Vorbis";
      Duration(file, serial, rate, preSkip, info);
      // The identification packet occupies its own BOS page in both mappings.
      pos += length;
      continue;
    }
    if (stream != serial) {
      pos += length;
      continue;
    }
    if (LE(h + 18) != seq++ || bool(h[5] & 1) != !packet.empty())
      return;
    for (unsigned i = 0; i < h[26]; ++i) {
      const size_t old = packet.size(), n = lace[i];
      if (old + n > MaxPacket)
        return;
      packet.resize(old + n);
      if (n && !file.Read(pos, packet.data() + old, n))
        return;
      pos += n;
      if (n < 255) {
        const size_t prefix = opus ? 8 : 7;
        if (packet.size() >= prefix &&
            !memcmp(packet.data(), opus ? "OpusTags" : "\3vorbis", prefix))
          Comments(packet, prefix, info, artwork);
        return;
      }
    }
  }
}
}
