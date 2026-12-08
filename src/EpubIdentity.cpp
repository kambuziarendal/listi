// SPDX-License-Identifier: MIT
#include "EpubIdentity.h"
#include "ArchiveJobChecks.h"
#include "ArchiveTextLocale.h"
#include "DocumentPackage.h"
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

namespace Listi {
namespace {
using ArchiveJobChecks::FD;
using namespace DocumentPackage;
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
      !DocumentPackage::BoundedZip(pin.n, before.st_size, "application/epub+zip")) return false;
  try {
    CheckBook(pin.n);
  } catch (const DocumentPackage::InvalidDocument &) { return false; }
    catch (const std::runtime_error &) { return false; } // optional native libraries
  return !fstat(pin.n, &after) && !lstat(path.c_str(), &named) &&
         ArchiveJobChecks::Unchanged(before, after) && ArchiveJobChecks::Unchanged(before, named);
}
}
