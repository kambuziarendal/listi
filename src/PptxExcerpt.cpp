// SPDX-License-Identifier: MIT
#include "PptxExcerpt.h"
#include "ArchiveTextLocale.h"
#include "OfficePackage.h"
#include <set>

namespace Listi {
namespace {
using namespace DocumentPackage;
constexpr std::string_view rels = "http://schemas.openxmlformats.org/officeDocument/2006/relationships";
constexpr std::string_view strictRels = "http://purl.oclc.org/ooxml/officeDocument/relationships";
constexpr std::string_view relRoot = "http://schemas.openxmlformats.org/package/2006/relationships|Relationships";
constexpr std::string_view relElement = "http://schemas.openxmlformats.org/package/2006/relationships|Relationship";
constexpr size_t maxText = 64 * 1024;

bool Tag(std::string_view name, std::string_view local, std::string_view ns, std::string_view strict) {
  auto split = name.find('|');
  return split != name.npos && name.substr(split + 1) == local &&
         (name.substr(0, split) == ns || name.substr(0, split) == strict);
}

bool Presentation(std::string_view name, std::string_view local) {
  return Tag(name, local, "http://schemas.openxmlformats.org/presentationml/2006/main",
             "http://purl.oclc.org/ooxml/presentationml/main");
}

bool Drawing(std::string_view name, std::string_view local) {
  return Tag(name, local, "http://schemas.openxmlformats.org/drawingml/2006/main",
             "http://purl.oclc.org/ooxml/drawingml/main");
}

std::vector<std::string> SlidePaths(DynamicLibrary &xml, const Parts &manifest) {
  std::map<std::string, std::string> targets;
  ParseXml(xml, manifest.at("ppt/_rels/presentation.xml.rels"), [&](const Elements &p, const char **attrs) {
    if (p.size() == 1) Check(p.front() == relRoot);
    if (p.size() != 2 || p.back() != relElement) return;
    auto type = Attr(attrs, "Type");
    auto slash = type.rfind('/');
    if (slash == type.npos || std::string_view(type).substr(slash + 1) != "slide") return;
    auto ns = std::string_view(type).substr(0, slash);
    if (ns != rels && ns != strictRels) return;
    auto id = Attr(attrs, "Id");
    Check(!id.empty() && targets.emplace(id, PartTarget("ppt/presentation.xml", attrs)).second);
  });
  std::vector<std::string> paths;
  std::set<std::string> used;
  ParseXml(xml, manifest.at("ppt/presentation.xml"), [&](const Elements &p, const char **attrs) {
    if (p.size() == 1) Check(Presentation(p.front(), "presentation"));
    if (p.size() != 3 || !Presentation(p[1], "sldIdLst") || !Presentation(p[2], "sldId")) return;
    auto id = Attr(attrs, std::string(rels) + "|id");
    if (id.empty()) id = Attr(attrs, std::string(strictRels) + "|id");
    auto target = targets.find(id);
    Check(paths.size() < 8192 && target != targets.end() && used.insert(target->second).second);
    paths.push_back(target->second);
  });
  return paths;
}

void ExtractSlide(DynamicLibrary &xml, const std::string &bytes, const std::function<bool()> &proceed,
                  SlideExcerpt &slide) {
  size_t paragraph = 0;
  bool sawTree = false, sawParagraph = false;
  auto append = [&](std::string_view value) {
    if (slide.truncated) return;
    size_t room = maxText - slide.text.size();
    if (value.size() > room) {
      while (room && (static_cast<unsigned char>(value[room]) & 0xc0) == 0x80) --room;
      slide.truncated = true;
    }
    slide.text.append(value.substr(0, room));
  };
  ParseXml(xml, bytes, [&](const Elements &p, const char **) {
    Check(proceed());
    if (p.size() == 1) Check(Presentation(p.front(), "sld"));
    if (p.size() < 3 || !Presentation(p[1], "cSld") || !Presentation(p[2], "spTree")) return;
    sawTree = true;
    // Text shapes and table cells both have a text body containing DrawingML paragraphs.
    if (Drawing(p.back(), "p") &&
        (Presentation(p[p.size() - 2], "txBody") || Drawing(p[p.size() - 2], "txBody"))) {
      if (sawParagraph) append("\n");
      sawParagraph = true;
      paragraph = p.size();
    } else if (paragraph && p.size() == paragraph + 1 && Drawing(p.back(), "br")) {
      append("\n");
    }
  }, [&](const Elements &p, std::string_view value) {
    if (paragraph && p.size() == paragraph + 2 && Drawing(p.back(), "t") &&
        (Drawing(p[paragraph], "r") || Drawing(p[paragraph], "fld"))) append(value);
  }, [&](const Elements &p) {
    if (p.size() == paragraph) paragraph = 0;
  });
  Check(sawTree);
}
}

SlideExcerpt ReadPptxSlide(int fd, off_t size, int page, const std::function<bool()> &proceed) {
  using namespace DocumentPackage;
  try {
    Check(BoundedZipDirectory(fd, size));
    ArchiveTextLocale locale;
    DynamicLibrary zip({"libarchive.so.13", "libarchive.so"});
    DynamicLibrary xml({"libexpat.so.1", "libexpat.so"});
    if (!zip.Available() || !xml.Available())
      throw std::runtime_error("PPTX slide excerpt unavailable: archive or XML library missing.");
    Parts manifest{{"[Content_Types].xml", {}}, {"ppt/presentation.xml", {}}, {"ppt/_rels/presentation.xml.rels", {}}};
    LoadParts(fd, zip, manifest, kMiB, 3 * kMiB, proceed);
    RequireMainPart(xml, manifest.at("[Content_Types].xml"), "/ppt/presentation.xml",
                    "application/vnd.openxmlformats-officedocument.presentationml.presentation.main+xml");
    auto paths = SlidePaths(xml, manifest);
    Check(page >= 1 && size_t(page) <= paths.size());
    Parts selected{{paths[page - 1], {}}};
    LoadParts(fd, zip, selected, 4 * kMiB, 4 * kMiB, proceed);
    SlideExcerpt slide;
    slide.count = static_cast<int>(paths.size());
    ExtractSlide(xml, selected.begin()->second, proceed, slide);
    return slide;
  } catch (const InvalidDocument &) {
    throw std::runtime_error("PPTX slide excerpt unavailable: invalid, unsupported or oversized presentation.");
  }
}
}
