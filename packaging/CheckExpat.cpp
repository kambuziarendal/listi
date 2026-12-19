// SPDX-License-Identifier: MIT
// Exercise the same dynamically loaded XML API as core and listi_inspect.
#include "../src/DocumentPackage.h"
#include <cstdio>

int main() {
  try {
    DynamicLibrary xml({"libexpat.so.1", "libexpat.so"});
    if (xml.Available()) {
      std::string text;
      Listi::DocumentPackage::ParseXml(xml, "<test>ready</test>",
          [](const auto &, const char **) {},
          [&](const auto &, std::string_view part) { text += part; });
      if (text == "ready") return 0;
    }
  } catch (...) {
    // Missing entry point or an incompatible parser.
  }
  std::fputs("Listi and listi_inspect need a working Expat XML reader (libexpat.so.1 or libexpat.so).\n",
             stderr);
  return 1;
}
