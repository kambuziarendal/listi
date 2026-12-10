// SPDX-License-Identifier: MIT
#pragma once
#include "DocumentPackage.h"
#include <map>

namespace Listi::DocumentPackage {
using Parts = std::map<std::string, std::string, std::less<>>;

inline void LoadParts(int fd, DynamicLibrary &zip, Parts &parts, size_t partLimit,
                      size_t totalLimit, const std::function<bool()> &proceed) {
  VisitZip(zip, fd, [&](std::string_view name, size_t length, archive *entry) {
    Check(proceed());
    auto part = parts.find(name);
    if (part == parts.end()) return;
    Check(length <= totalLimit && part->second.empty());
    part->second = Contents(zip, entry, length, partLimit);
    totalLimit -= length;
  });
  for (const auto &part : parts) Check(!part.second.empty());
}

inline std::string PartTarget(const std::string &source, const char **attrs) {
  auto mode = Attr(attrs, "TargetMode");
  Check(mode.empty() || mode == "Internal");
  auto target = Attr(attrs, "Target");
  Check(!target.empty());
  return target.front() == '/' ? RelativeItem("", target.substr(1)) : RelativeItem(source, target);
}

inline void RequireMainPart(DynamicLibrary &xml, const std::string &types, std::string_view part,
                            std::string_view mime) {
  constexpr std::string_view root = "http://schemas.openxmlformats.org/package/2006/content-types|Types";
  constexpr std::string_view entry = "http://schemas.openxmlformats.org/package/2006/content-types|Override";
  bool found = false;
  ParseXml(xml, types, [&](const Elements &path, const char **attrs) {
    if (path.size() == 2 && path[0] == root && path[1] == entry &&
        Attr(attrs, "PartName") == part) {
      Check(!found && Attr(attrs, "ContentType") == mime);
      found = true;
    }
  });
  Check(found);
}

}
