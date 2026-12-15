// SPDX-License-Identifier: MIT
#include "AudioMetadataInternal.h"
#include "ArchiveJobChecks.h"
#include <charconv>
#include <fcntl.h>
#include <strings.h>

namespace Listi::AudioReader {
std::string Text(const uint8_t *data, size_t size) {
  if (!size || size > MaxText)
    return {};
  while (size && !data[size - 1])
    --size;
  // Most current tag containers specify UTF-8. Do not feed broken fragments
  // or embedded controls to labels, indexes and the private listening store.
  std::string text;
  for (size_t i = 0; i < size;) {
    const size_t start = i;
    const uint8_t c = data[i++];
    if (c < 0x80) {
      if (c >= 0x20 && c != 0x7f)
        text.push_back(char(c));
      else if (c == '\t' || c == '\r' || c == '\n')
        text.push_back(' ');
      else
        return {};
      continue;
    }
    if (c < 0xc2 || c > 0xf4)
      return {};
    size_t tails = c < 0xe0 ? 1 : c < 0xf0 ? 2 : 3;
    if (size - i < tails)
      return {};
    unsigned cp = c & (0x7f >> (tails + 1));
    for (size_t j = 0; j < tails; ++j) {
      if ((data[i] & 0xc0) != 0x80)
        return {};
      cp = (cp << 6) | (data[i++] & 63);
    }
    if ((tails == 2 && cp < 0x800) || (tails == 3 && cp < 0x10000) ||
        (cp >= 0xd800 && cp <= 0xdfff) || cp > 0x10ffff)
      return {};
    text.append(reinterpret_cast<const char *>(data + start), i - start);
  }
  return text;
}

static int Positive(std::string_view s) {
  s = s.substr(0, s.find('/'));
  if (s.empty())
    return 0;
  int n = 0;
  auto parsed = std::from_chars(s.data(), s.data() + s.size(), n);
  return parsed.ec == std::errc() && parsed.ptr == s.data() + s.size() && n > 0
             ? n
             : 0;
}

void Field(AudioMetadata &info, std::string_view key, std::string value) {
  if (value.empty())
    return;
  auto &t = info.tags;
  std::string *dest = nullptr;
  if (key == "TITLE")
    dest = &t.title;
  else if (key == "ARTIST")
    dest = &t.artist;
  else if (key == "ALBUM")
    dest = &t.album;
  else if (key == "ALBUMARTIST" || key == "ALBUM ARTIST")
    dest = &t.albumArtist;
  else if (key == "AUTHOR")
    dest = &info.author;
  else if (key == "SHOW" || key == "PODCASTSHOW" || key == "PODCASTTITLE")
    dest = &info.show;
  else if (key == "DATE" || key == "YEAR") {
    dest = &info.date;
    if (!t.year && value.size() >= 4)
      t.year = Positive(std::string_view(value).substr(0, 4));
  } else if (key == "TRACKNUMBER" && !t.track)
    t.track = Positive(value);
  else if (key == "DISCNUMBER" && !t.disc)
    t.disc = Positive(value);
  if (dest && dest->empty())
    *dest = std::move(value);
}

namespace {
void Wave(Region file, AudioMetadata &info) {
  uint8_t hdr[12];
  if (!file.Read(0, hdr, 12) || memcmp(hdr, "RIFF", 4) ||
      memcmp(hdr + 8, "WAVE", 4))
    return;
  const uint64_t end = 8ULL + LE(hdr + 4);
  if (end < 12 || end > file.size)
    return;
  uint32_t rate = 0, audioBytes = 0;
  uint64_t pos = 12;
  for (unsigned i = 0; i < 16384 && pos + 8 <= end; ++i) {
    if (!file.Read(pos, hdr, 8))
      return;
    const uint32_t length = LE(hdr + 4);
    pos += 8;
    if (length > end - pos)
      return;
    auto chunk = file.Slice(pos, length);
    if (!memcmp(hdr, "fmt ", 4) && length >= 16) {
      uint8_t format[16];
      if (!chunk.Read(0, format, 16))
        return;
      if ((format[0] || format[1]) && (format[2] || format[3]))
        rate = LE(format + 8);
    } else if (!memcmp(hdr, "data", 4))
      audioBytes = length;
    else if (!memcmp(hdr, "LIST", 4) && chunk.Read(0, hdr, 4) &&
             !memcmp(hdr, "INFO", 4)) {
      uint64_t p = 4;
      for (unsigned j = 0; j < 1024 && chunk.Read(p, hdr, 8); ++j) {
        const uint32_t n = LE(hdr + 4);
        p += 8;
        if (!chunk.Has(p, n))
          break;
        const std::string id(reinterpret_cast<char *>(hdr), 4);
        const char *key = id == "INAM"                     ? "TITLE"
                          : id == "IART"                   ? "ARTIST"
                          : id == "IPRD"                   ? "ALBUM"
                          : id == "ICRD"                   ? "DATE"
                          : (id == "ITRK" || id == "IPRT") ? "TRACKNUMBER"
                                                           : nullptr;
        if (key) {
          auto data = chunk.Slice(p, n).Load(MaxText);
          Field(info, key, Text(data.data(), data.size()));
        }
        p += uint64_t(n) + (n & 1);
      }
    }
    pos += uint64_t(length) + (length & 1);
  }
  info.valid = rate && audioBytes;
  if (info.valid) {
    info.format = "WAV";
    info.tags.durationMs = Milliseconds(audioBytes, rate);
  }
}

}

uint64_t AfterId3(Region file) {
  uint8_t hdr[10];
  if (!file.Read(0, hdr, 10) || memcmp(hdr, "ID3", 3))
    return 0;
  if (hdr[3] < 2 || hdr[3] > 4 || (hdr[6] | hdr[7] | hdr[8] | hdr[9]) & 128)
    return 0;
  return 10 + ((hdr[3] == 4 && (hdr[5] & 16)) ? 10 : 0) +
         (uint32_t(hdr[6]) << 21 | uint32_t(hdr[7]) << 14 |
          uint32_t(hdr[8]) << 7 | hdr[9]);
}
}

namespace Listi {
using namespace AudioReader;
static bool Extension(const std::string &path, const char *suffix) {
  const size_t n = strlen(suffix);
  return path.size() >= n &&
         !strcasecmp(path.c_str() + path.size() - n, suffix);
}
bool IsExtendedAudioFilename(const std::string &path) {
  for (auto *ext : {".ogg", ".oga", ".opus", ".m4a", ".m4b", ".wav", ".aac"})
    if (Extension(path, ext))
      return true;
  return false;
}

AudioMetadata ReadAudioMetadata(const std::string &path,
                                const struct stat &expected, bool artwork) {
  if (!S_ISREG(expected.st_mode) || expected.st_size < 0)
    return {};
  ArchiveJobChecks::FD fd(
      open(path.c_str(), O_RDONLY | O_NONBLOCK | O_NOFOLLOW | O_CLOEXEC));
  struct stat current;
  if (fd.n < 0 || fstat(fd.n, &current) ||
      !ArchiveJobChecks::Unchanged(expected, current))
    return {};
  Region file{fd.n, 0, uint64_t(current.st_size)};
  AudioMetadata info;
  uint8_t header[12]{};
  if (!file.Read(0, header, sizeof(header)))
    return {};
  if (!memcmp(header, "OggS", 4))
    Ogg(file, info, artwork);
  else if (!memcmp(header, "RIFF", 4))
    Wave(file, info);
  else if (!memcmp(header + 4, "ftyp", 4))
    Mp4(file, info, artwork);
  else {
    const uint64_t start = AfterId3(file);
    if (!file.Read(start, header, 7))
      return {};
    if (!memcmp(header, "fLaC", 4) && (header[4] & 127) == 0)
      info.format = "FLAC";
    else if (header[0] == 0xff && (header[1] & 0xf6) == 0xf0 &&
             ((header[2] >> 2) & 15) < 13) {
      const unsigned frameLength = ((header[3] & 3) << 11) |
                                   (unsigned(header[4]) << 3) |
                                   (header[5] >> 5);
      if (frameLength >= (header[1] & 1 ? 7 : 9) &&
          file.Has(start, frameLength))
        info.format = "AAC";
    } else if (header[0] == 0xff && (header[1] & 0xe0) == 0xe0 &&
               (header[1] & 6) == 2 && (header[1] & 24) != 8 &&
               (header[2] >> 4) != 15 && (header[2] & 12) != 12)
      info.format = "MP3";
    if (!info.format.empty()) {
      info.valid = true;
      info.tags = ReadLegacyAlbumTags(path, expected, info.pictureSeen);
      if (!artwork)
        info.tags.cover.clear();
      info.date = info.tags.date;
      LegacyChapters(file, start, info);
    }
  }
  if (!info.valid || fstat(fd.n, &current) ||
      !ArchiveJobChecks::Unchanged(expected, current) ||
      lstat(path.c_str(), &current) ||
      !ArchiveJobChecks::Unchanged(expected, current))
    return {};
  if (info.author.empty())
    info.author = info.tags.albumArtist.empty() ? info.tags.artist
                                                : info.tags.albumArtist;
  info.tags.date = info.date;
  return info;
}
}
