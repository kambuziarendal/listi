// SPDX-License-Identifier: MIT
#pragma once
#include "DynamicLibrary.h"
#include <archive.h>
#include <archive_entry.h>
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <functional>
#include <memory>
#include <string_view>
#include <unistd.h>
#include <vector>

// Haiku's normal runtime includes narrow-character Expat without its SDK.
// Use only its stable public C interface, with native declarations when installed.
#if __has_include(<expat.h>)
#include <expat.h>
#else
struct XML_ParserStruct;
using XML_Parser = XML_ParserStruct *;
enum XML_Status { XML_STATUS_ERROR, XML_STATUS_OK, XML_STATUS_SUSPENDED };
extern "C" {
XML_Parser XML_ParserCreateNS(const char *, char);
void XML_ParserFree(XML_Parser);
void XML_SetUserData(XML_Parser, void *);
void XML_SetElementHandler(XML_Parser, void (*)(void *, const char *, const char **),
                          void (*)(void *, const char *));
void XML_SetCharacterDataHandler(XML_Parser, void (*)(void *, const char *, int));
void XML_SetStartDoctypeDeclHandler(XML_Parser, void (*)(void *, const char *, const char *, const char *, int));
XML_Status XML_Parse(XML_Parser, const char *, int, int);
XML_Status XML_StopParser(XML_Parser, unsigned char);
}
#endif

namespace Listi::DocumentPackage {
constexpr size_t kMiB = 1024 * 1024;
struct InvalidDocument {};
inline void Check(bool ok) { if (!ok) throw InvalidDocument{}; }

inline uint32_t U16(const uint8_t *p) { return p[0] | uint32_t(p[1]) << 8; }
inline uint32_t U32(const uint8_t *p) { return U16(p) | U16(p + 2) << 16; }

inline bool BoundedZipDirectory(int fd, off_t size) {
  if (size < 22 || size > 256 * off_t(kMiB)) return false;
  // Bound libarchive's seekable central-directory allocation *before* opening it.
  std::vector<uint8_t> tail(std::min<off_t>(size, 65535 + 22));
  const off_t offset = size - tail.size();
  if (pread(fd, tail.data(), tail.size(), offset) != ssize_t(tail.size())) return false;
  for (int i = int(tail.size()) - 22; i >= 0; --i) {
    const auto *p = tail.data() + i;
    if (U32(p) != 0x06054b50 || size_t(i) + 22 + U16(p + 20) != tail.size()) continue;
    return !U16(p + 4) && !U16(p + 6) && U16(p + 8) == U16(p + 10) &&
           U16(p + 10) <= 8192 && U32(p + 12) <= 4 * kMiB &&
           int64_t(U32(p + 16)) + U32(p + 12) == offset + i;
  }
  return false;
}

inline bool BoundedZip(int fd, off_t size, std::string_view mime) {
  // Both ODF and EPUB identify the package with a first, uncompressed mimetype.
  const size_t firstSize = 38 + mime.size();
  std::vector<uint8_t> first(firstSize);
  if (size < off_t(firstSize) || size > 256 * off_t(kMiB) ||
      pread(fd, first.data(), first.size(), 0) != ssize_t(first.size()) ||
      U32(first.data()) != 0x04034b50 || (U16(&first[6]) & 1) || U16(&first[8]) ||
      U16(&first[26]) != 8 || U16(&first[28]) != 0 ||
      memcmp(&first[30], "mimetype", 8) || memcmp(&first[38], mime.data(), mime.size())) return false;

  if (!(U16(&first[6]) & 8) && (U32(&first[18]) != mime.size() || U32(&first[22]) != mime.size()))
    return false;

  return BoundedZipDirectory(fd, size);
}

inline bool InternalPath(std::string_view path) {
  if (path.empty() || path.size() > 2048 || path.find_first_of(":\\?#") != path.npos) return false;
  while (!path.empty()) {
    const auto slash = path.find('/');
    const auto part = path.substr(0, slash);
    if (part.empty() || part == "." || part == ".." ||
        std::any_of(part.begin(), part.end(), [](unsigned char c){ return c < 32 || c == 127; }))
      return false;
    if (slash == path.npos) break;
    path.remove_prefix(slash + 1);
  }
  return true;
}

// Resolve relative package IRIs strictly inside the archive. Raw ZIP names
// are not decoded: an escaped space in an OPF href names a literal ZIP space.
inline std::string RelativeItem(const std::string &base, std::string_view href) {
  Check(!href.empty() && href.front() != '/' && href.size() <= 2048 && href.back() != '/');
  std::string decoded;
  auto hex = [](char c) -> int {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
  };
  for (size_t i = 0; i < href.size(); ++i) {
    char c = href[i];
    if (c == '%') {
      Check(i + 2 < href.size());
      const int high = hex(href[i + 1]), low = hex(href[i + 2]);
      Check(high >= 0 && low >= 0);
      c = char(high * 16 + low);
      Check(c != '/');
      i += 2;
    }
    decoded += c;
  }
  std::string path = base.substr(0, base.rfind('/') + 1);
  std::string_view rest(decoded);
  while (!rest.empty()) {
    auto end = rest.find('/');
    auto part = rest.substr(0, end);
    if (part == "..") {
      Check(!path.empty());
      path.pop_back();
      path.resize(path.rfind('/') + 1);
    } else if (part != ".") {
      Check(InternalPath(part));
      path.append(part);
      if (end != rest.npos) path += '/';
    }
    if (end == rest.npos) break;
    rest.remove_prefix(end + 1);
  }
  Check(InternalPath(path) && path.back() != '/');
  return path;
}

using Visit = std::function<void(std::string_view, size_t, archive *)>;
inline void VisitZip(DynamicLibrary &lib, int fd, const Visit &visit) {
  using Ptr = std::unique_ptr<archive, decltype(&archive_read_free)>;
  Ptr reader(LIBCALL(lib, archive_read_new)(), LIBCALL(lib, archive_read_free));
  Check(reader && lseek(fd, 0, SEEK_SET) == 0 &&
        LIBCALL(lib, archive_read_support_format_zip_seekable)(reader.get()) == ARCHIVE_OK &&
        LIBCALL(lib, archive_read_open_fd)(reader.get(), fd, 65536) == ARCHIVE_OK);
  size_t count = 0;
  archive_entry *entry;
  const auto next = LIBCALL(lib, archive_read_next_header);
  int status;
  while ((status = next(reader.get(), &entry)) == ARCHIVE_OK) {
    Check(++count <= 8192);
    auto name = LIBCALL(lib, archive_entry_pathname)(entry);
    Check(name && InternalPath(name) && !LIBCALL(lib, archive_entry_is_encrypted)(entry));
    const auto type = LIBCALL(lib, archive_entry_filetype)(entry);
    if (type == AE_IFDIR) continue;
    const auto size = LIBCALL(lib, archive_entry_size)(entry);
    Check(type == AE_IFREG && size >= 0 && size <= int64_t(1024 * kMiB));
    visit(name, size_t(size), reader.get());
  }
  Check(status == ARCHIVE_EOF);
}

inline std::string Contents(DynamicLibrary &lib, archive *entry, size_t size, size_t limit) {
  Check(size && size <= limit);
  const auto read = LIBCALL(lib, archive_read_data);
  std::string bytes(size, '\0');
  for (size_t pos = 0; pos < size;) {
    const auto n = read(entry, bytes.data() + pos, size - pos);
    Check(n > 0);
    pos += size_t(n);
  }
  char end;
  Check(read(entry, &end, 1) == 0);
  return bytes;
}

using Elements = std::vector<std::string>;
using Element = std::function<void(const Elements &, const char **)>;
using Text = std::function<void(const Elements &, std::string_view)>;
struct XmlReader {
  XML_Parser parser;
  decltype(&XML_StopParser) stop;
  const Element &visit;
  const Text &text;
  const std::function<void(const Elements &)> &end;
  Elements path;
  static void Start(void *data, const char *name, const char **attrs) {
    auto &self = *static_cast<XmlReader *>(data);
    try {
      Check(self.path.size() < 128 && strlen(name) <= 2048);
      self.path.emplace_back(name);
      self.visit(self.path, attrs);
    } catch (...) { self.stop(self.parser, 0); }
  }
  static void End(void *data, const char *) {
    auto &self = *static_cast<XmlReader *>(data);
    try {
      if (self.end) self.end(self.path);
      if (!self.path.empty()) self.path.pop_back();
    } catch (...) { self.stop(self.parser, 0); }
  }
  static void Characters(void *data, const char *value, int length) {
    auto &self = *static_cast<XmlReader *>(data);
    try { self.text(self.path, std::string_view(value, length)); }
    catch (...) { self.stop(self.parser, 0); }
  }
  static void Doctype(void *data, const char *, const char *system, const char *publicId, int internal) {
    auto &self = *static_cast<XmlReader *>(data);
    if (system || publicId || internal) self.stop(self.parser, 0);
  }
};

inline void ParseXml(DynamicLibrary &lib, const std::string &bytes, const Element &visit, const Text &text = {},
                     const std::function<void(const Elements &)> &end = {}) {
  auto parser = LIBCALL(lib, XML_ParserCreateNS)(nullptr, '|');
  Check(parser);
  const std::unique_ptr<XML_ParserStruct, decltype(&XML_ParserFree)> owner(parser, LIBCALL(lib, XML_ParserFree));
  XmlReader state{parser, LIBCALL(lib, XML_StopParser), visit, text, end, {}};
  LIBCALL(lib, XML_SetUserData)(parser, &state);
  LIBCALL(lib, XML_SetElementHandler)(parser, &XmlReader::Start, &XmlReader::End);
  if (text) LIBCALL(lib, XML_SetCharacterDataHandler)(parser, &XmlReader::Characters);
  LIBCALL(lib, XML_SetStartDoctypeDeclHandler)(parser, &XmlReader::Doctype);
  // No external entity handler is registered. Nothing can fetch a URI.
  Check(LIBCALL(lib, XML_Parse)(parser, bytes.data(), int(bytes.size()), 1) == XML_STATUS_OK);
}

inline std::string Attr(const char **attrs, std::string_view name) {
  for (; *attrs; attrs += 2) if (attrs[0] == name) return attrs[1];
  return {};
}

}
