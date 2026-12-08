// SPDX-License-Identifier: MIT
#pragma once
#include "DisplayPathBytes.h"
#include <string_view>

namespace Listi {
template<class Entries>
std::string ProjectTemplatePreview(const std::string &folder, const Entries &entries) {
  std::string text = "Project template in " + DisplayPathBytes(folder) + "\n";
  for (const char *name : {"src", "docs", "README.md"}) {
    bool recorded = false;
    for (const auto &entry : entries) {
      if (!entry->parent && entry->name == name) {
        recorded = true;
        break;
      }
    }
    text += name == std::string_view("README.md") ? "\nEmpty file: " : "\nFolder: ";
    text += name;
    text += recorded ? " — name already listed" : " — not in listing";
  }
  return text + "\n\nPreview only; nothing created. The listing does not reserve or verify names.";
}
}
