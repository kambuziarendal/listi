// SPDX-License-Identifier: MIT
#include "XlsxExcerpt.h"
#include "ArchiveTextLocale.h"
#include "OfficePackage.h"
#include "XlsxWorksheet.h"
#include <map>

namespace Listi {
namespace {
using namespace DocumentPackage;
using namespace Xlsx;
constexpr std::string_view workbook = "xl/workbook.xml";
constexpr std::string_view rels = "http://schemas.openxmlformats.org/officeDocument/2006/relationships";
constexpr std::string_view strictRels = "http://purl.oclc.org/ooxml/officeDocument/relationships";

struct Sheet {
  std::string name, id;
};

std::vector<Sheet> Sheets(DynamicLibrary &xml, const std::string &bytes, bool &limited) {
  std::vector<Sheet> sheets;
  ParseXml(xml, bytes, [&](const Elements &p, const char **attrs) {
    if (p.size() == 1) Check(SheetTag(p.front(), "workbook"));
    if (!PathIs(p, {"workbook", "sheets", "sheet"})) return;
    if (sheets.size() >= 16) {
      limited = true;
      return;
    }
    auto name = Attr(attrs, "name");
    auto id = Attr(attrs, std::string(rels) + "|id");
    if (id.empty()) id = Attr(attrs, std::string(strictRels) + "|id");
    Check(!id.empty() && !name.empty() && name.size() <= 128);
    sheets.push_back({std::move(name), std::move(id)});
  });
  Check(!sheets.empty());
  return sheets;
}

struct Targets {
  std::map<std::string, std::string> sheets;
  std::string strings;
};

Targets ResolveTargets(DynamicLibrary &xml, const std::string &bytes) {
  constexpr std::string_view root = "http://schemas.openxmlformats.org/package/2006/relationships|Relationships";
  constexpr std::string_view child = "http://schemas.openxmlformats.org/package/2006/relationships|Relationship";
  Targets targets;
  ParseXml(xml, bytes, [&](const Elements &p, const char **attrs) {
    if (p.size() == 1) Check(p.front() == root);
    if (p.size() != 2 || p.back() != child) return;
    const std::string type = Attr(attrs, "Type");
    const size_t slash = type.rfind('/');
    if (slash == type.npos) return;
    const auto base = std::string_view(type).substr(0, slash);
    const auto kind = std::string_view(type).substr(slash + 1);
    if ((base != rels && base != strictRels) || (kind != "worksheet" && kind != "sharedStrings")) return;
    auto path = PartTarget(std::string(workbook), attrs);
    if (kind == "worksheet") {
      auto id = Attr(attrs, "Id");
      Check(!id.empty() && targets.sheets.emplace(std::move(id), std::move(path)).second);
    } else {
      Check(targets.strings.empty());
      targets.strings = std::move(path);
    }
  });
  return targets;
}
}

std::string ReadXlsxExcerpt(int fd, off_t size, const std::function<bool()> &proceed,
                            bool &truncated) {
  using namespace DocumentPackage;
  truncated = false;
  try {
    Check(BoundedZipDirectory(fd, size));
    ArchiveTextLocale locale;
    DynamicLibrary zip({"libarchive.so.13", "libarchive.so"});
    DynamicLibrary xml({"libexpat.so.1", "libexpat.so"});
    if (!zip.Available() || !xml.Available())
      throw std::runtime_error("XLSX cell excerpt unavailable: archive or XML library missing.");

    Parts manifest{{"[Content_Types].xml", {}}, {"xl/_rels/workbook.xml.rels", {}}, {"xl/workbook.xml", {}}};
    LoadParts(fd, zip, manifest, kMiB, 3 * kMiB, proceed);
    RequireMainPart(xml, manifest.at("[Content_Types].xml"), "/xl/workbook.xml",
                    "application/vnd.openxmlformats-officedocument.spreadsheetml.sheet.main+xml");
    const auto sheets = Sheets(xml, manifest.at("xl/workbook.xml"), truncated);
    const auto targets = ResolveTargets(xml, manifest.at("xl/_rels/workbook.xml.rels"));

    Parts parts;
    for (const auto &sheet : sheets) {
      const auto found = targets.sheets.find(sheet.id);
      Check(found != targets.sheets.end() && parts.try_emplace(found->second).second);
    }
    if (!targets.strings.empty()) Check(parts.try_emplace(targets.strings).second);
    LoadParts(fd, zip, parts, 4 * kMiB, 16 * kMiB, proceed);
    std::vector<std::string> strings;
    if (!targets.strings.empty()) strings = Xlsx::ReadStrings(xml, parts.at(targets.strings), proceed);
    std::string result;
    for (const auto &sheet : sheets) {
      if (!result.empty()) result += "\n\n";
      result += "Sheet: " + sheet.name;
      const auto rows = Xlsx::ReadRows(xml, parts.at(targets.sheets.at(sheet.id)), proceed, strings, truncated);
      result += rows.empty() ? "\n(No stored cells)" : rows;
    }
    return result;
  } catch (const InvalidDocument &) {
    throw std::runtime_error("XLSX cell excerpt unavailable: invalid, unsupported or oversized workbook.");
  }
}
}
