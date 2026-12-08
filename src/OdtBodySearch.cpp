// SPDX-License-Identifier: MIT
#include "OdtBodySearch.h"
#include "ArchiveTextLocale.h"
#include "DocumentPackage.h"
#include <charconv>

namespace Listi {
namespace {
using namespace DocumentPackage;
constexpr std::string_view mime = "application/vnd.oasis.opendocument.text";
constexpr std::string_view office = "urn:oasis:names:tc:opendocument:xmlns:office:1.0|";
constexpr std::string_view text = "urn:oasis:names:tc:opendocument:xmlns:text:1.0|";
constexpr std::string_view table = "urn:oasis:names:tc:opendocument:xmlns:table:1.0|";

std::string_view Local(std::string_view name, std::string_view ns) {
  return name.substr(0, ns.size()) == ns ? name.substr(ns.size()) : std::string_view();
}

bool InBody(const Elements &p) {
  return p.size() >= 3 && Local(p[0], office) == "document-content" &&
      Local(p[1], office) == "body" && Local(p[2], office) == "text";
}

// Match only paragraphs in the text flow, not tracked deletions, annotations,
// styles, attribute values or text in embedded objects.
bool Paragraph(const Elements &p) {
  if (!InBody(p) || p.size() < 4) return false;
  const auto name = Local(p.back(), text);
  if (name != "p" && name != "h") return false;
  for (size_t i = 3; i + 1 < p.size(); ++i) {
    const auto block = Local(p[i], text);
    if (block == "section" || block == "list" || block == "list-header" || block == "list-item")
      continue;
    const auto cell = Local(p[i], table);
    if (cell != "table" && cell != "table-row" && cell != "table-cell" &&
        cell != "table-header-rows" && cell != "table-rows" && cell != "table-row-group")
      return false;
  }
  return true;
}

bool MatchesBody(DynamicLibrary &xml, const std::string &bytes, std::string_view needle,
                 const std::function<bool()> &proceed, const OdtParagraphVisitor &visitParagraph) {
  constexpr size_t maxText = 4 * kMiB;
  size_t paragraphDepth = 0, emitted = 0;
  bool body = false, match = false, pendingSpace = false;
  std::string line;
  auto append = [&](size_t count, char c) {
    Check(count <= maxText - emitted);
    line.append(count, c);
    emitted += count;
  };
  auto inlinePath = [&](const Elements &p, size_t depth) {
    if (!paragraphDepth || depth < paragraphDepth) return false;
    for (size_t i = paragraphDepth; i < depth; ++i) {
      const auto tag = Local(p[i], text);
      if (tag != "span" && tag != "a") return false;
    }
    return true;
  };
  ParseXml(xml, bytes, [&](const Elements &p, const char **attrs) {
    Check(proceed());
    body |= p.size() == 3 && InBody(p);
    if (Paragraph(p)) {
      paragraphDepth = p.size();
      pendingSpace = false;
    } else if (paragraphDepth && p.size() > paragraphDepth) {
      const auto tag = Local(p.back(), text);
      if (tag != "s" && tag != "tab" && tag != "line-break") return;
      if (!inlinePath(p, p.size() - 1)) return;
      size_t count = 1;
      if (tag == "s") {
        const auto value = Attr(attrs, std::string(text) + "c");
        if (!value.empty()) {
          const auto parsed = std::from_chars(value.data(), value.data() + value.size(), count);
          Check(parsed.ec == std::errc() && parsed.ptr == value.data() + value.size() && count);
        }
      }
      if (pendingSpace) append(1, ' ');
      pendingSpace = false;
      append(count, tag == "tab" ? '\t' : tag == "line-break" ? '\n' : ' ');
    }
  }, [&](const Elements &p, std::string_view value) {
    if (!inlinePath(p, p.size())) return;
    for (char c : value) {
      if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
        pendingSpace = !line.empty();
      } else {
        if (pendingSpace) append(1, ' ');
        pendingSpace = false;
        append(1, c);
      }
    }
  }, [&](const Elements &p) {
    if (p.size() == paragraphDepth) {
      match |= line.find(needle) != line.npos;
      if (visitParagraph) visitParagraph(line);
      line.clear();
      paragraphDepth = 0;
    }
  });
  Check(body);
  return match;
}
}

OdtMatch SearchOdtBody(int fd, off_t size, std::string_view needle,
                       const std::function<bool()> &proceed, const OdtParagraphVisitor &visitParagraph) {
  using namespace DocumentPackage;
  try {
    Check(BoundedZip(fd, size, mime));
    ArchiveTextLocale locale;
    DynamicLibrary zip({"libarchive.so.13", "libarchive.so"});
    DynamicLibrary xml({"libexpat.so.1", "libexpat.so"});
    Check(zip.Available() && xml.Available());
    bool typed = false;
    std::string content;
    VisitZip(zip, fd, [&](std::string_view name, size_t length, archive *entry) {
      Check(proceed());
      if (name == "mimetype") {
        Check(!typed && Contents(zip, entry, length, mime.size()) == mime);
        typed = true;
      } else if (name == "content.xml") {
        Check(content.empty());
        content = Contents(zip, entry, length, 4 * kMiB);
      }
    });
    Check(typed && !content.empty());
    return MatchesBody(xml, content, needle, proceed, visitParagraph) ? OdtMatch::Yes : OdtMatch::No;
  } catch (const InvalidDocument &) {
  } catch (const std::runtime_error &) {
    // Optional native library or symbol not available.
  }
  return proceed() ? OdtMatch::Unreadable : OdtMatch::Cancelled;
}
}
