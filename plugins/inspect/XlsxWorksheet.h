// SPDX-License-Identifier: MIT
#pragma once
#include "DocumentPackage.h"

namespace Listi::Xlsx {
using DocumentPackage::Elements;
using Proceed = std::function<bool()>;

inline bool SheetTag(std::string_view name, std::string_view local) {
  const size_t split = name.find('|');
  const auto ns = name.substr(0, split);
  return split != name.npos && name.substr(split + 1) == local &&
      (ns == "http://schemas.openxmlformats.org/spreadsheetml/2006/main" ||
       ns == "http://purl.oclc.org/ooxml/spreadsheetml/main");
}
inline bool PathIs(const Elements &path, std::initializer_list<std::string_view> tags) {
  return path.size() == tags.size() && std::equal(path.begin(), path.end(), tags.begin(), SheetTag);
}

std::vector<std::string> ReadStrings(DynamicLibrary &xml, const std::string &bytes, const Proceed &);
std::string ReadRows(DynamicLibrary &xml, const std::string &bytes, const Proceed &,
                     const std::vector<std::string> &strings, bool &limited);
}
