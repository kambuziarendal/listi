// SPDX-License-Identifier: MIT
#include "MusicTags.h"
#include "AudioFrameDuration.h"
#include "ArchiveJobChecks.h"
#include <algorithm>
#include <charconv>
#include <cstring>
#include <fcntl.h>
#include <string_view>
#include <strings.h>
#include <unistd.h>

namespace Listi {
namespace {
using Byte = unsigned char;
constexpr size_t kMaxText = 16 * 1024;
constexpr size_t kMaxCover = 8 * 1024 * 1024;
constexpr unsigned kMaxFields = 1024;

// Skip unneeded metadata, padding and audio by offset.
struct Section {
  int fd;
  off_t pos, end;
  const char *memory = nullptr;
  bool Skip(size_t n) {
    if (n > uint64_t(end - pos)) return false;
    pos += n;
    return true;
  }
  bool Read(void *out, size_t size) {
    if (size > uint64_t(end - pos)) return false;
    if (memory) {
      memcpy(out, memory + pos, size);
      pos += size;
      return true;
    }
    auto *p = static_cast<Byte *>(out);
    while (size) {
      ssize_t n = pread(fd, p, size, pos);
      if (n < 0 && errno == EINTR) continue;
      if (n <= 0) return false;
      size -= n;
      pos += n;
      p += n;
    }
    return true;
  }
  bool ReadLE(uint32_t &n) {
    Byte b[4];
    if (!Read(b, sizeof(b))) return false;
    n = b[0] | uint32_t(b[1]) << 8 | uint32_t(b[2]) << 16 | uint32_t(b[3]) << 24;
    return true;
  }
};

uint32_t Number(const Byte *p, unsigned length, bool syncsafe = false) {
  uint32_t value = 0;
  for (unsigned i = 0; i < length; ++i) {
    if (syncsafe && (p[i] & 0x80)) return UINT32_MAX;
    value = (value << (syncsafe ? 7 : 8)) | p[i];
  }
  return value;
}

bool ReadBE(Section &section, uint32_t &value) {
  Byte bytes[4];
  if (!section.Read(bytes, sizeof(bytes))) return false;
  value = Number(bytes, 4);
  return true;
}

void AppendUTF8(std::string &s, unsigned cp) {
  if (cp < 0x80) { s += char(cp); return; }
  unsigned tails = cp < 0x800 ? 1 : cp < 0x10000 ? 2 : 3;
  s += char((tails == 1 ? 0xc0 : tails == 2 ? 0xe0 : 0xf0) | (cp >> (6 * tails)));
  while (tails--) s += char(0x80 | ((cp >> (6 * tails)) & 0x3f));
}

// ID3 text encodings: Latin-1, UTF-16 with BOM, UTF-16BE, and UTF-8.
// Present the first value from multi-value frames, never broken UTF-8.
std::string DecodeText(std::string_view bytes, Byte encoding) {
  std::string out;
  if (encoding == 1 || encoding == 2) {
    bool little = false;
    if (encoding == 1) {
      if (bytes.substr(0, 2) == "\xff\xfe") little = true;
      else if (bytes.substr(0, 2) != "\xfe\xff") return {};
      bytes.remove_prefix(2);
    }
    auto unit = [&](size_t n) {
      Byte a = bytes[n], b = bytes[n + 1];
      return unsigned(little ? (b << 8 | a) : (a << 8 | b));
    };
    for (size_t i = 0; i < bytes.size(); i += 2) {
      if (i + 2 > bytes.size()) return {};
      unsigned c = unit(i);
      if (!c) break;
      if (c >= 0xd800 && c <= 0xdbff) {
        if (i + 4 > bytes.size()) return {};
        unsigned low = unit(i + 2);
        if (low < 0xdc00 || low > 0xdfff) return {};
        c = 0x10000 + ((c - 0xd800) << 10) + low - 0xdc00;
        i += 2;
      } else if (c >= 0xdc00 && c <= 0xdfff) return {};
      AppendUTF8(out, c);
    }
  } else if (encoding == 0 || encoding == 3) {
    bytes = bytes.substr(0, bytes.find('\0'));
    for (size_t i = 0; i < bytes.size(); ++i) {
      Byte c = bytes[i];
      unsigned cp = c;
      if (encoding == 3 && c >= 0x80) {
        if (c < 0xc2 || c > 0xf4) return {};
        size_t more = c < 0xe0 ? 1 : c < 0xf0 ? 2 : 3;
        cp = c & (0x7f >> (more + 1));
        for (size_t j = 0; j < more; ++j) {
          if (++i == bytes.size() || (Byte(bytes[i]) & 0xc0) != 0x80) return {};
          cp = (cp << 6) | (Byte(bytes[i]) & 63);
        }
        if ((more == 2 && cp < 0x800) || (more == 3 && cp < 0x10000) ||
            (cp >= 0xd800 && cp <= 0xdfff) || cp > 0x10ffff) return {};
      }
      AppendUTF8(out, cp);
    }
  }
  return out;
}

template<typename Integer>
Integer PositiveNumber(std::string_view number) {
  Integer value = 0;
  if (number.empty()) return 0;
  const auto *end = number.data() + number.size();
  const auto parsed = std::from_chars(number.data(), end, value);
  return parsed.ec == std::errc() && parsed.ptr == end && value > 0 ? value : 0;
}

void SetText(MusicTags &tags, std::string_view field, std::string value) {
  const std::string_view number(value);
  if (field == "ARTIST" && tags.artist.empty()) tags.artist = std::move(value);
  else if (field == "TITLE" && tags.title.empty()) tags.title = std::move(value);
  else if (field == "ALBUM" && tags.album.empty()) tags.album = std::move(value);
  else if (field == "TRACKNUMBER" && !tags.track)
    tags.track = PositiveNumber<int32_t>(number.substr(0, number.find('/')));
  else if (field == "DISCNUMBER" && !tags.disc)
    tags.disc = PositiveNumber<int32_t>(number.substr(0, number.find('/')));
  else if (field == "DATE" || field == "YEAR") {
    if (number.size() < 4 || (number.size() > 4 && number[4] != '-')) return;
    const int year = PositiveNumber<int32_t>(number.substr(0, 4));
    if (year && (tags.date.empty() || (field == "DATE" && tags.date.size() == 4))) {
      tags.year = year;
      tags.date = std::move(value);
    }
  }
  else if (field == "LENGTH" && !tags.durationMs)
    tags.durationMs = PositiveNumber<int64_t>(number);
  else if ((field == "ALBUMARTIST" || field == "ALBUM ARTIST") && tags.albumArtist.empty())
    tags.albumArtist = std::move(value);
}

bool VorbisComments(Section block, MusicTags &tags, bool album) {
  uint32_t size, count;
  if (!block.ReadLE(size) || !block.Skip(size) || !block.ReadLE(count)) return false;
  for (unsigned i = 0; i < std::min(count, kMaxFields); ++i) {
    if (!block.ReadLE(size) || size > uint64_t(block.end - block.pos)) return false;
    if (size > kMaxText) {
      block.Skip(size);
      continue;
    }
    char prefix[13];
    const auto prefixSize = std::min<size_t>(album ? sizeof(prefix) : 12, size);
    if (!block.Read(prefix, prefixSize)) return false;
    std::string_view candidate(prefix, prefixSize);
    const size_t split = candidate.find('=');
    std::string key(candidate.substr(0, split));
    for (auto &c : key)
      if (c >= 'a' && c <= 'z') c -= 'a' - 'A';
    const bool common = key == "ARTIST" || key == "TITLE" || key == "ALBUM" || key == "TRACKNUMBER";
    const bool albumField = album && (key == "ALBUMARTIST" || key == "ALBUM ARTIST" ||
                                     key == "DATE" || key == "YEAR" || key == "DISCNUMBER");
    if (split == std::string::npos || !(common || albumField)) {
      block.Skip(size - prefixSize);
      continue;
    }
    std::string value(candidate.substr(split + 1));
    const auto copied = value.size();
    value.resize(size - split - 1);
    if (!block.Read(value.data() + copied, size - prefixSize)) return false;
    SetText(tags, key, DecodeText(value, 3));
  }
  return true;
}

constexpr unsigned kFrontCover = 3;

bool ImageMime(std::string_view mime) {
  return mime.size() > 6 && mime.substr(0, 6) == "image/";
}

bool StreamInfo(Section block, MusicTags &tags) {
  Byte info[34];
  if (block.end - block.pos != off_t(sizeof(info)) || !block.Read(info, sizeof(info))) return false;
  const auto rate = Number(info + 10, 3) >> 4;
  const auto samples = (uint64_t(info[13] & 0x0f) << 32) | Number(info + 14, 4);
  if (rate && samples) tags.durationMs = samples * 1000 / rate;
  return true;
}

void FlacPicture(Section block, MusicTags &tags, bool &frontCover, AudioReader::FlacStatus *status) {
  uint32_t type, size;
  char mime[64];
  if (!ReadBE(block, type) || (!tags.cover.empty() && type != kFrontCover) ||
      !ReadBE(block, size) || size > sizeof(mime) || !block.Read(mime, size) ||
      !ImageMime({mime, size})) return;
  // Skip the description and the dimensions, depth and palette count.
  if (!ReadBE(block, size) || !block.Skip(size) || !block.Skip(16) ||
      !ReadBE(block, size) || !size || size != uint64_t(block.end - block.pos)) return;
  if (size > kMaxCover) {
    if (status) status->largePicture = true;
    return;
  }
  std::vector<uint8_t> cover(size);
  if (!block.Read(cover.data(), size)) return;
  tags.cover = std::move(cover);
  frontCover = type == kFrontCover;
}

void FLAC(Section input, MusicTags &tags, bool *pictureSeen, AudioReader::FlacStatus *status) {
  const bool album = pictureSeen != nullptr;
  bool frontCover = false;
  for (unsigned i = 0; i < kMaxFields; ++i) {
    Byte header[4];
    if (!input.Read(header, 4)) return;
    auto start = input.pos;
    if (!input.Skip(Number(header + 1, 3))) return;
    Section block{input.fd, start, input.pos};
    const auto type = header[0] & 0x7f;
    if (status && !i && (type != 0 || block.end - block.pos != 34)) return;
    if (type == 4) {
      if (!VorbisComments(block, tags, album) && status) return;
      if (!album) return;
    }
    if (album && i == 0 && type == 0 && !StreamInfo(block, tags) && status) return;
    if (album && type == 6) {
      *pictureSeen = true;
      if (!frontCover) FlacPicture(block, tags, frontCover, status);
    }
    if (header[0] & 0x80) {
      if (status) status->complete = true;
      return;
    }
  }
}

std::string_view FrameField(std::string_view id, bool album) {
  if (id == "TIT2" || id == "TT2") return "TITLE";
  if (id == "TPE1" || id == "TP1") return "ARTIST";
  if (id == "TALB" || id == "TAL") return "ALBUM";
  if (id == "TRCK" || id == "TRK") return "TRACKNUMBER";
  if (!album) return {};
  if (id == "TPOS" || id == "TPA") return "DISCNUMBER";
  if (id == "TDRC" || id == "TYER" || id == "TYE") return "DATE";
  if (id == "TLEN" || id == "TLE") return "LENGTH";
  if (id == "TPE2" || id == "TP2") return "ALBUMARTIST";
  return {};
}

void RemoveUnsynchronization(std::string &data) {
  size_t used = 0;
  for (size_t j = 0; j < data.size(); ++j) {
    data[used++] = data[j];
    if (Byte(data[j]) == 0xff && j + 1 < data.size() && data[j + 1] == 0) ++j;
  }
  data.resize(used);
}

void ID3Picture(std::string_view data, unsigned version, MusicTags &tags, bool &frontCover) {
  if (data.size() < 2 || Byte(data[0]) > 3) return;
  const auto encoding = Byte(data[0]);
  data.remove_prefix(1);
  if (version == 2) {
    const auto format = data.substr(0, 3);
    if (format != "JPG" && format != "PNG" && format != "GIF" && format != "BMP") return;
    data.remove_prefix(3);
  } else {
    const auto split = data.find('\0');
    if (split == std::string_view::npos || !ImageMime(data.substr(0, split))) return;
    data.remove_prefix(split + 1);
  }
  if (data.empty()) return;
  const auto type = Byte(data[0]);
  if (!tags.cover.empty() && type != kFrontCover) return;
  data.remove_prefix(1);
  const size_t unit = encoding == 1 || encoding == 2 ? 2 : 1;
  // UTF-16 descriptions use a two-byte terminator aligned to a code unit.
  for (size_t i = 0; i + unit < data.size() && i < kMaxText; i += unit) {
    if (data[i] || (unit == 2 && data[i + 1])) continue;
    data.remove_prefix(i + unit);
    if (data.size() > kMaxCover) return;
    tags.cover.assign(data.begin(), data.end());
    frontCover = type == kFrontCover;
    return;
  }
}

void ID3v2(Section input, MusicTags &tags, bool *pictureSeen) {
  const bool album = pictureSeen != nullptr;
  Byte header[10];
  if (!input.Read(header, 10) || memcmp(header, "ID3", 3)) return;
  unsigned version = header[3], flags = header[5];
  if (version < 2 || version > 4 || (version == 2 && (flags & 0x40))) return;
  auto size = Number(header + 6, 4, true);
  if (size == UINT32_MAX || size > uint64_t(input.end - input.pos)) return;
  input.end = input.pos + size;
  std::string decoded;
  if (version < 4 && (flags & 0x80)) {
    // v2.2/3 frame lengths count decoded bytes. Unlike v2.4 it is not
    // possible to seek across pictures without first decoding their bytes.
    if (size > 4 * 1024 * 1024) return;
    decoded.resize(size);
    if (!input.Read(decoded.data(), size)) return;
    RemoveUnsynchronization(decoded);
    input = {input.fd, 0, off_t(decoded.size()), decoded.data()};
  }
  if (flags & 0x40) {
    if (!input.Read(header, 4)) return;
    size = Number(header, 4, version == 4);
    if (version == 4 && size < 4) return;
    if (!input.Skip(version == 4 ? size - 4 : size)) return;
  }
  unsigned idSize = version == 2 ? 3 : 4;
  bool frontCover = false;
  // Do not repeatedly allocate and decode large malformed or non-front frames.
  size_t pictureBudget = 2 * (kMaxCover + kMaxText);
  for (unsigned i = 0; i < kMaxFields; ++i) {
    if (!input.Read(header, version == 2 ? 6 : 10) || !header[0]) return;
    size = Number(header + idSize, idSize, version == 4);
    off_t start = input.pos;
    if (!input.Skip(size)) return;
    const std::string_view id(reinterpret_cast<char *>(header), idSize);
    const auto field = FrameField(id, album);
    const bool picture = album && !frontCover && (id == "APIC" || id == "PIC");
    if (picture) *pictureSeen = true;
    if (size < 2 || (picture ? size > kMaxCover + kMaxText || size > pictureBudget
                             : field.empty() || size > kMaxText)) continue;
    Byte format = version == 2 ? 0 : header[9];
    if ((version == 3 && format) || (version == 4 && (format & ~0x03))) continue;
    Section payload{input.fd, start, input.pos, input.memory};
    if ((format & 1) && !payload.Skip(4)) continue; // optional data length indicator
    std::string data(size_t(payload.end - payload.pos), '\0');
    if (data.empty() || !payload.Read(data.data(), data.size())) continue;
    if (version == 4 && ((format & 2) || (flags & 0x80)))
      RemoveUnsynchronization(data);
    if (picture) {
      pictureBudget -= size;
      ID3Picture(data, version, tags, frontCover);
    } else {
      SetText(tags, field, DecodeText(std::string_view(data).substr(1), Byte(data[0])));
    }
  }
}

void ID3v1(Section input, MusicTags &tags, bool album) {
  if (input.end < 128) return;
  input.pos = input.end - 128;
  char data[128];
  if (!input.Read(data, 128) || memcmp(data, "TAG", 3)) return;
  auto text = [&](size_t offset) {
    std::string_view value(data + offset, 30);
    while (!value.empty() && (value.back() == ' ' || value.back() == 0)) value.remove_suffix(1);
    return DecodeText(value, 0);
  };
  SetText(tags, "TITLE", text(3));
  SetText(tags, "ARTIST", text(33));
  SetText(tags, "ALBUM", text(63));
  if (!tags.track && !data[125]) tags.track = Byte(data[126]);
  if (album) SetText(tags, "YEAR", std::string(data + 93, 4));
}

MusicTags ReadTags(const std::string &path, const struct stat &expected, bool *pictureSeen,
                   AudioReader::FlacStatus *status = nullptr) {
  if (!S_ISREG(expected.st_mode)) return {};
  ArchiveJobChecks::FD source(open(path.c_str(), O_RDONLY | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK));
  struct stat snapshot;
  auto current = [&] { return source.n >= 0 && fstat(source.n, &snapshot) == 0 &&
                              ArchiveJobChecks::Unchanged(expected, snapshot); };
  if (!current()) return {};
  Section input{source.n, 0, snapshot.st_size};
  MusicTags tags;
  char magic[4];
  // Skip by offset even when a leading ID3 tag exceeds the media kit's probe window.
  const auto start = AudioReader::AfterId3({source.n, 0, uint64_t(input.end)});
  if (input.Skip(start) && input.Read(magic, 4) && !memcmp(magic, "fLaC", 4))
    FLAC(input, tags, pictureSeen, status);
  else {
    input.pos = 0;
    ID3v2(input, tags, pictureSeen);
    ID3v1(input, tags, pictureSeen != nullptr);
    if (pictureSeen && !tags.durationMs && start < uint64_t(snapshot.st_size))
      tags.durationMs = AudioReader::FrameDuration({source.n, start, uint64_t(snapshot.st_size)-start});
  }
  if (current()) return tags;
  if (pictureSeen) *pictureSeen = false;
  if (status) *status = {};
  return {};
}
}

MusicTags AudioReader::ReadFlacAlbum(const std::string &path, const struct stat &expected,
                                     bool &pictureSeen, FlacStatus &status) {
  pictureSeen = false;
  status = {};
  return ReadTags(path, expected, &pictureSeen, &status);
}

std::string DecodeID3Text(std::string_view payload, uint8_t encoding) {
  return payload.size() <= kMaxText ? DecodeText(payload, encoding) : std::string{};
}

std::string MusicValue(const MusicTags &tags, const char *key) {
  if (!strcmp(key, "Audio:Artist")) return tags.artist;
  if (!strcmp(key, "Media:Title")) return tags.title;
  if (!strcmp(key, "Audio:Album")) return tags.album;
  if (!strcmp(key, "Audio:Track") && tags.track > 0) return std::to_string(tags.track);
  return {};
}

namespace {
bool HasSuffix(const std::string& path, const char* suffix) {
  const auto dot = path.rfind('.');
  return dot != std::string::npos && !strcasecmp(path.c_str()+dot, suffix);
}
}
bool IsPanelBook(const std::string& path) { return HasSuffix(path, ".m4b"); }
bool IsPanelFileOnly(const std::string& path) {
  for (auto ext : {".wma", ".ape", ".wv", ".aiff", ".aif"})
    if (HasSuffix(path, ext)) return true;
  return false;
}

bool IsMusicFilename(const std::string &path) {
  size_t dot = path.rfind('.');
  if (dot == std::string::npos) return false;
  const char *extension = path.c_str() + dot;
  return !strcasecmp(extension, ".mp3") || !strcasecmp(extension, ".flac") ||
         (strcasecmp(extension, ".m4b") && IsExtendedAudioFilename(path));
}

MusicTags ReadMusicTags(const std::string &path, const struct stat &expected) {
  if (IsExtendedAudioFilename(path)) return ReadAudioMetadata(path, expected).tags;
  return ReadTags(path, expected, nullptr);
}

MusicTags ReadAlbumTags(const std::string &path, const struct stat &expected) {
  bool pictureSeen;
  return ReadAlbumTags(path, expected, pictureSeen);
}

MusicTags ReadAlbumTags(const std::string &path, const struct stat &expected, bool &pictureSeen) {
  if (IsExtendedAudioFilename(path)) {
    auto metadata = ReadAudioMetadata(path, expected, true);
    pictureSeen = metadata.pictureSeen;
    return std::move(metadata.tags);
  }
  return ReadLegacyAlbumTags(path, expected, pictureSeen);
}

MusicTags ReadLegacyAlbumTags(const std::string &path, const struct stat &expected, bool &pictureSeen) {
  pictureSeen = false;
  return ReadTags(path, expected, &pictureSeen);
}
}
