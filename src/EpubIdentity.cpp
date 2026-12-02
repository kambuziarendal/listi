// SPDX-License-Identifier: MIT
#include "EpubIdentity.h"
#include "ArchiveJobChecks.h"
#include "ArchiveTextLocale.h"
#include "DynamicLibrary.h"
#include <archive.h>
#include <archive_entry.h>
#include <fcntl.h>
#include <unistd.h>
#ifdef __HAIKU__
#include <fs_info.h>
#endif

#include <algorithm>
#include <array>
#include <cstring>
#include <functional>
#include <map>
#include <memory>
#include <set>
#include <string_view>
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

namespace Listi {
namespace {
using ArchiveJobChecks::FD;
constexpr size_t kMiB = 1024 * 1024;
struct InvalidBook {};
void Check(bool ok) { if (!ok) throw InvalidBook{}; }

uint32_t U16(const uint8_t *p) { return p[0] | uint32_t(p[1]) << 8; }
uint32_t U32(const uint8_t *p) { return U16(p) | U16(p + 2) << 16; }

bool BoundedZip(int fd, off_t size) {
  // OCF's first entry is stored, has no local extra field, and has this exact MIME.
  std::array<uint8_t, 58> first{};
  if (size < 80 || size > 256 * off_t(kMiB) ||
      pread(fd, first.data(), first.size(), 0) != ssize_t(first.size()) ||
      U32(first.data()) != 0x04034b50 || (U16(&first[6]) & 1) || U16(&first[8]) ||
      U16(&first[26]) != 8 || U16(&first[28]) != 0 ||
      memcmp(&first[30], "mimetypeapplication/epub+zip", 28)) return false;

  // Without a ZIP data descriptor both lengths are recorded in this header.
  if (!(U16(&first[6]) & 8) && (U32(&first[18]) != 20 || U32(&first[22]) != 20))
    return false;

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

bool InternalPath(std::string_view path) {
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
std::string RelativeItem(const std::string &base, std::string_view href) {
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
void VisitZip(DynamicLibrary &lib, int fd, const Visit &visit) {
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

std::string Contents(DynamicLibrary &lib, archive *entry, size_t size, size_t limit) {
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
    auto &path = static_cast<XmlReader *>(data)->path;
    if (!path.empty()) path.pop_back();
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

void ParseXml(DynamicLibrary &lib, const std::string &bytes, const Element &visit, const Text &text = {}) {
  auto parser = LIBCALL(lib, XML_ParserCreateNS)(nullptr, '|');
  Check(parser);
  const std::unique_ptr<XML_ParserStruct, decltype(&XML_ParserFree)> owner(parser, LIBCALL(lib, XML_ParserFree));
  XmlReader state{parser, LIBCALL(lib, XML_StopParser), visit, text, {}};
  LIBCALL(lib, XML_SetUserData)(parser, &state);
  LIBCALL(lib, XML_SetElementHandler)(parser, &XmlReader::Start, &XmlReader::End);
  if (text) LIBCALL(lib, XML_SetCharacterDataHandler)(parser, &XmlReader::Characters);
  LIBCALL(lib, XML_SetStartDoctypeDeclHandler)(parser, &XmlReader::Doctype);
  // No external entity handler is registered. Nothing can fetch a URI.
  Check(LIBCALL(lib, XML_Parse)(parser, bytes.data(), int(bytes.size()), 1) == XML_STATUS_OK);
}

std::string Attr(const char **attrs, std::string_view name) {
  for (; *attrs; attrs += 2) if (attrs[0] == name) return attrs[1];
  return {};
}

const std::string kContainer = "urn:oasis:names:tc:opendocument:xmlns:container|";
const std::string kOpf = "http://www.idpf.org/2007/opf|";
const std::string kXhtml = "http://www.w3.org/1999/xhtml|";
const std::string kSvg = "http://www.w3.org/2000/svg|";

void CheckBook(int fd) {
  ArchiveTextLocale locale;
  DynamicLibrary zip({"libarchive.so.13", "libarchive.so"});
  DynamicLibrary xml({"libexpat.so.1", "libexpat.so"});
  Check(zip.Available() && xml.Available());
  std::map<std::string, size_t, std::less<>> files;
  std::string container;
  VisitZip(zip, fd, [&](std::string_view name, size_t size, archive *entry) {
    Check(files.emplace(std::string(name), size).second);
    if (name == "mimetype") Check(Contents(zip, entry, size, 20) == "application/epub+zip");
    if (name == "META-INF/container.xml") container = Contents(zip, entry, size, 256 * 1024);
  });
  Check(files.count("mimetype") && !container.empty());
  std::string root;
  ParseXml(xml, container, [&](const Elements &p, const char **attrs) {
    Check(Attr(attrs, "http://www.w3.org/XML/1998/namespace|base").empty());
    if (p.size() == 3 && p[0] == kContainer + "container" && p[1] == kContainer + "rootfiles" &&
        p[2] == kContainer + "rootfile" && root.empty() &&
        Attr(attrs, "media-type") == "application/oebps-package+xml")
      root = RelativeItem("", Attr(attrs, "full-path"));
  });
  Check(files.count(root));
  std::string package;
  VisitZip(zip, fd, [&](std::string_view name, size_t size, archive *entry) {
    if (name == root) package = Contents(zip, entry, size, 2 * kMiB);
  });
  struct Item { std::string path, type; };
  std::map<std::string, Item> manifest;
  std::vector<std::string> spine;
  ParseXml(xml, package, [&](const Elements &p, const char **attrs) {
    Check(Attr(attrs, "http://www.w3.org/XML/1998/namespace|base").empty());
    if (p.size() != 3 || p[0] != kOpf + "package") return;
    if (p[1] == kOpf + "manifest" && p[2] == kOpf + "item") {
      auto id = Attr(attrs, "id"), type = Attr(attrs, "media-type");
      Check(Attr(attrs, "properties").find("remote-resources") == std::string::npos);
      auto path = RelativeItem(root, Attr(attrs, "href"));
      Check(!id.empty() && !type.empty() && files.count(path) &&
            manifest.emplace(id, Item{path, type}).second);
    } else if (p[1] == kOpf + "spine" && p[2] == kOpf + "itemref") {
      spine.push_back(Attr(attrs, "idref"));
    }
  });
  Check(!spine.empty());
  std::map<std::string, bool, std::less<>> documents;
  size_t remaining = 32 * kMiB;
  for (const auto &id : spine) {
    const auto it = manifest.find(id);
    Check(it != manifest.end());
    const auto &item = it->second;
    const bool svg = item.type == "image/svg+xml";
    Check(svg || item.type == "application/xhtml+xml");
    if (!documents.emplace(item.path, svg).second) continue;
    Check(files.at(item.path) <= remaining);
    remaining -= files.at(item.path);
  }
  bool anyContent = false;
  VisitZip(zip, fd, [&](std::string_view name, size_t size, archive *entry) {
    const auto doc = documents.find(name);
    if (doc == documents.end()) return;
    auto bytes = Contents(zip, entry, size, 4 * kMiB);
    bool documentRoot = false;
    auto inBody = [&](const Elements &p) {
      return p.size() >= 2 && p[0] == kXhtml + "html" && p[1] == kXhtml + "body";
    };
    ParseXml(xml, bytes, [&](const Elements &p, const char **attrs) {
      Check(Attr(attrs, "http://www.w3.org/XML/1998/namespace|base").empty());
      if ((p[0] == kSvg + "svg" || inBody(p)) && p.back().compare(0, kSvg.size(), kSvg) == 0) {
        const std::string_view shape = std::string_view(p.back()).substr(kSvg.size());
        for (auto name : {"path", "rect", "circle", "ellipse", "polygon", "polyline", "line", "use", "text", "image"})
          if (shape == name) anyContent = true;
      }
      if (doc->second) {
        documentRoot |= p[0] == kSvg + "svg";
      } else {
        documentRoot |= inBody(p);
        if (inBody(p) && p.back() == kXhtml + "img") {
          auto source = Attr(attrs, "src");
          if (source.rfind("data:image/", 0) != 0) {
            auto member = RelativeItem(doc->first, source.substr(0, source.find('#')));
            Check(files.count(member) && files.at(member));
          }
          anyContent = true;
        }
      }
    }, [&](const Elements &p, std::string_view text) {
      if (!anyContent && inBody(p) && p.back() != kXhtml + "script" && p.back() != kXhtml + "style" &&
          text.find_first_not_of(" \t\r\n") != text.npos) anyContent = true;
    });
    Check(documentRoot);
    documents.erase(doc);
  });
  Check(documents.empty() && anyContent);
}
}

bool IsLocalEpub(const std::string &path, const struct stat &expected) {
  if (path.empty() || path[0] != '/' || !S_ISREG(expected.st_mode)) return false;
#ifdef __HAIKU__
  fs_info volume{};
  if (fs_stat_dev(expected.st_dev, &volume) || (volume.flags & B_FS_IS_SHARED)) return false;
#endif
  struct stat before{}, after{}, named{};
  if (lstat(path.c_str(), &named) || !ArchiveJobChecks::Unchanged(named, expected)) return false;
  FD pin(open(path.c_str(), O_RDONLY | O_NONBLOCK | O_NOFOLLOW | O_CLOEXEC));
  if (pin.n < 0 || fstat(pin.n, &before) || !ArchiveJobChecks::Unchanged(before, expected) ||
      !BoundedZip(pin.n, before.st_size)) return false;
  try {
    CheckBook(pin.n);
  } catch (const InvalidBook &) { return false; }
    catch (const std::runtime_error &) { return false; } // optional native libraries
  return !fstat(pin.n, &after) && !lstat(path.c_str(), &named) &&
         ArchiveJobChecks::Unchanged(before, after) && ArchiveJobChecks::Unchanged(before, named);
}
}
