// SPDX-License-Identifier: MIT
#include "DocxExcerpt.h"
#include "ArchiveTextLocale.h"
#include "OfficePackage.h"

namespace Listi {
namespace {
using namespace DocumentPackage;
constexpr std::string_view transitional = "http://schemas.openxmlformats.org/wordprocessingml/2006/main|";
constexpr std::string_view strict = "http://purl.oclc.org/ooxml/wordprocessingml/main|";
constexpr std::string_view mainType =
    "application/vnd.openxmlformats-officedocument.wordprocessingml.document.main+xml";
constexpr size_t maxExcerpt = kDocxExcerptKiB * 1024;

std::string ExtractParagraphs(DynamicLibrary &xml, const std::string &body,
                              const std::function<bool()> &proceed, bool &truncated) {
  std::string result;
  std::string_view ns;
  size_t paragraph = 0;
  bool sawBody = false, sawParagraph = false;
  auto local = [&](std::string_view name) {
    return name.substr(0, ns.size()) == ns ? name.substr(ns.size()) : std::string_view();
  };
  auto append = [&](std::string_view value) {
    if (truncated) return;
    size_t count = maxExcerpt - result.size();
    if (value.size() > count) {
      while (count && (static_cast<unsigned char>(value[count]) & 0xc0) == 0x80) --count;
      truncated = true;
    }
    result.append(value.substr(0, count));
  };
  // Accept only runs in the displayed paragraph, never field instructions,
  // deleted runs, drawing fallbacks or text from a different document part.
  auto inRun = [&](const Elements &p) {
    if (!paragraph || p.size() < paragraph + 2 || local(p[p.size() - 2]) != "r") return false;
    for (size_t i = paragraph; i + 2 < p.size(); ++i) {
      const auto tag = local(p[i]);
      if (tag != "hyperlink" && tag != "ins" && tag != "sdt" && tag != "sdtContent" &&
          tag != "smartTag" && tag != "fldSimple") return false;
    }
    return true;
  };
  ParseXml(xml, body, [&](const Elements &p, const char **) {
    Check(proceed());
    if (p.size() == 1) {
      ns = std::string_view(p[0]).substr(0, strict.size()) == strict ? strict : transitional;
      Check(local(p[0]) == "document");
    } else if (p.size() == 2 && local(p.back()) == "body") {
      Check(!sawBody);
      sawBody = true;
    } else if (p.size() >= 3 && local(p[1]) == "body" && local(p.back()) == "p") {
      for (size_t i = 2; i + 1 < p.size(); ++i) {
        const auto tag = local(p[i]);
        if (tag != "tbl" && tag != "tr" && tag != "tc" && tag != "sdt" && tag != "sdtContent")
          return;
      }
      paragraph = p.size();
      if (sawParagraph) append("\n");
      sawParagraph = true;
    } else if (inRun(p)) {
      const auto tag = local(p.back());
      if (tag == "tab") append("\t");
      if (tag == "br" || tag == "cr") append("\n");
    }
  }, [&](const Elements &p, std::string_view value) {
    if (local(p.back()) == "t" && inRun(p)) append(value);
  }, [&](const Elements &p) {
    if (p.size() == paragraph) paragraph = 0;
  });
  Check(sawBody);
  return result;
}
}

std::string ReadDocxExcerpt(int fd, off_t size, const std::function<bool()> &proceed,
                            bool &truncated) {
  using namespace DocumentPackage;
  truncated = false;
  try {
    Check(BoundedZipDirectory(fd, size));
    ArchiveTextLocale locale;
    DynamicLibrary zip({"libarchive.so.13", "libarchive.so"});
    DynamicLibrary xml({"libexpat.so.1", "libexpat.so"});
    if (!zip.Available() || !xml.Available())
      throw std::runtime_error("DOCX text excerpt unavailable: archive or XML library missing.");
    std::string types, body;
    VisitZip(zip, fd, [&](std::string_view name, size_t length, archive *entry) {
      Check(proceed());
      if (name == "[Content_Types].xml") {
        Check(types.empty());
        types = Contents(zip, entry, length, kMiB);
      } else if (name == "word/document.xml") {
        Check(body.empty());
        body = Contents(zip, entry, length, 4 * kMiB);
      }
    });
    Check(!types.empty() && !body.empty());
    RequireMainPart(xml, types, "/word/document.xml", mainType);
    return ExtractParagraphs(xml, body, proceed, truncated);
  } catch (const InvalidDocument &) {
    throw std::runtime_error("DOCX text excerpt unavailable: invalid, unsupported or oversized document.");
  }
}
}
