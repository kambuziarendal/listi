// SPDX-License-Identifier: MIT
#pragma once
#include "MediaFolderKind.h"
#include <vector>

class BWindow;

namespace Listi {
enum class OrganizeScope { All, Movies, Series };
struct OrganizeRow {
  std::string source, group, leaf, savedGroup;
  bool hasGroup = false;
  OrganizeScope kind = OrganizeScope::All;
};
struct OrganizePlan {
  std::string path;
  struct stat folder{};
  bool bfs = false;
  std::map<std::string, struct stat> members;
  std::vector<OrganizeRow> rows;
  std::vector<std::string> unchanged;
};
OrganizePlan PreviewOrganizer(const std::string&, dev_t, ino_t, OrganizeScope);
std::string OrganizerConflict(const OrganizePlan&);
void ApplyOrganizer(const OrganizePlan&, bool attributes, std::vector<std::string>& results);

inline constexpr unsigned kOrganizeMedia = 'mo53', kFindSubtitles = 'su53';
BWindow* OpenMediaOrganizer(const std::string&, dev_t, ino_t, OrganizeScope = OrganizeScope::All);
void OpenSubtitleSearch(const std::string&, dev_t, ino_t);
}
