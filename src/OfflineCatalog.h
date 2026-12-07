// SPDX-License-Identifier: MIT
#pragma once
#include <Message.h>
#include <functional>
#include <string>
#include <vector>

namespace Listi {
// Last-known names, not references to live files.
struct CatalogSource {
  std::string root;
  int64 device = -1, node = -1, created = 0;
  int32 nanos = 0;
  std::string volumeKey;
  bool SourcePresent() const;
  bool MatchesSource(const CatalogSource &current) const;
};
struct OfflineCatalog : CatalogSource {
  std::vector<std::string> names;

  static OfflineCatalog Capture(const std::string &folder, const std::function<bool()> &proceed,
                                const CatalogSource *expected = nullptr);
  static OfflineCatalog Read(const std::string &file);
  void Save(const std::string &file) const;
  std::vector<std::string> PairedNames(const std::string &first, const std::string &second) const;
  std::vector<std::string> Matches(const std::string &needle) const;
};
void OpenOfflineCatalog(const char *initialFolder);
}
