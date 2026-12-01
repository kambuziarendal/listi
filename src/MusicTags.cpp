// SPDX-License-Identifier: MIT
#include "MusicTags.h"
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
constexpr unsigned kMaxFields = 1024;

// Read only selected text. Cover images, padding and audio are skipped by offset.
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

void SetText(MusicTags &tags, std::string_view field, std::string value) {
  if (field == "ARTIST" && tags.artist.empty()) tags.artist = std::move(value);
  else if (field == "TITLE" && tags.title.empty()) tags.title = std::move(value);
  else if (field == "ALBUM" && tags.album.empty()) tags.album = std::move(value);
  else if (field == "TRACKNUMBER" && !tags.track) {
    std::string_view number(value);
    number = number.substr(0, number.find('/'));
    int32_t n = 0;
    auto parsed = std::from_chars(number.data(), number.data() + number.size(), n);
    if (parsed.ec == std::errc() && parsed.ptr == number.data() + number.size() && n > 0)
      tags.track = n;
  }
}

void VorbisComments(Section block, MusicTags &tags) {
  uint32_t size, count;
  if (!block.ReadLE(size) || !block.Skip(size) || !block.ReadLE(count)) return;
  for (unsigned i = 0; i < std::min(count, kMaxFields); ++i) {
    if (!block.ReadLE(size) || size > uint64_t(block.end - block.pos)) return;
    if (size > kMaxText) {
      block.Skip(size);
      continue;
    }
    char prefix[12];
    const auto prefixSize = std::min<size_t>(sizeof(prefix), size);
    if (!block.Read(prefix, prefixSize)) return;
    std::string_view candidate(prefix, prefixSize);
    const size_t split = candidate.find('=');
    std::string key(candidate.substr(0, split));
    for (auto &c : key)
      if (c >= 'a' && c <= 'z') c -= 'a' - 'A';
    if (split == std::string::npos ||
        (key != "ARTIST" && key != "TITLE" && key != "ALBUM" && key != "TRACKNUMBER")) {
      block.Skip(size - prefixSize);
      continue;
    }
    std::string value(candidate.substr(split + 1));
    const auto copied = value.size();
    value.resize(size - split - 1);
    if (!block.Read(value.data() + copied, size - prefixSize)) return;
    SetText(tags, key, DecodeText(value, 3));
  }
}

void FLAC(Section input, MusicTags &tags) {
  for (unsigned i = 0; i < kMaxFields; ++i) {
    Byte header[4];
    if (!input.Read(header, 4)) return;
    auto start = input.pos;
    if (!input.Skip(Number(header + 1, 3))) return;
    if ((header[0] & 0x7f) == 4) {
      VorbisComments({input.fd, start, input.pos}, tags);
      return;
    }
    if (header[0] & 0x80) return;
  }
}

std::string_view FrameField(std::string_view id) {
  if (id == "TIT2" || id == "TT2") return "TITLE";
  if (id == "TPE1" || id == "TP1") return "ARTIST";
  if (id == "TALB" || id == "TAL") return "ALBUM";
  if (id == "TRCK" || id == "TRK") return "TRACKNUMBER";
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

void ID3v2(Section input, MusicTags &tags) {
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
  for (unsigned i = 0; i < kMaxFields; ++i) {
    if (!input.Read(header, version == 2 ? 6 : 10) || !header[0]) return;
    size = Number(header + idSize, idSize, version == 4);
    off_t start = input.pos;
    if (!input.Skip(size)) return;
    auto field = FrameField({reinterpret_cast<char *>(header), idSize});
    if (field.empty() || size < 2 || size > kMaxText) continue;
    Byte format = version == 2 ? 0 : header[9];
    if ((version == 3 && format) || (version == 4 && (format & ~0x03))) continue;
    Section payload{input.fd, start, input.pos, input.memory};
    if ((format & 1) && !payload.Skip(4)) continue; // optional data length indicator
    std::string data(size_t(payload.end - payload.pos), '\0');
    if (data.empty() || !payload.Read(data.data(), data.size())) continue;
    if (version == 4 && ((format & 2) || (flags & 0x80)))
      RemoveUnsynchronization(data);
    SetText(tags, field, DecodeText(std::string_view(data).substr(1), Byte(data[0])));
  }
}

void ID3v1(Section input, MusicTags &tags) {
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
}
}

bool IsMusicFilename(const std::string &path) {
  size_t dot = path.rfind('.');
  if (dot == std::string::npos) return false;
  const char *extension = path.c_str() + dot;
  return !strcasecmp(extension, ".mp3") || !strcasecmp(extension, ".flac");
}

MusicTags ReadMusicTags(const std::string &path, const struct stat &expected) {
  if (!S_ISREG(expected.st_mode)) return {};
  ArchiveJobChecks::FD source(open(path.c_str(), O_RDONLY | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK));
  struct stat snapshot;
  auto current = [&] { return source.n >= 0 && fstat(source.n, &snapshot) == 0 &&
                              ArchiveJobChecks::Unchanged(expected, snapshot); };
  if (!current()) return {};
  Section input{source.n, 0, snapshot.st_size};
  MusicTags tags;
  char magic[4];
  if (input.Read(magic, 4) && !memcmp(magic, "fLaC", 4)) FLAC(input, tags);
  else {
    input.pos = 0;
    ID3v2(input, tags);
    ID3v1(input, tags);
  }
  return current() ? tags : MusicTags{};
}
}
