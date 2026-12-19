// SPDX-License-Identifier: MIT
#pragma once
#include <string>
#include <strings.h>
#include <sys/stat.h>

namespace Listi {
// Prefer the existing cover names, then a matching episode image, then
// deterministic local artwork. Never use directory links or hidden files.
inline int SpokenCoverRank(const std::string& name, const std::string& stem,
                           int standard, const struct stat& st, dev_t device) {
  if (name.empty() || name.front()=='.' || !S_ISREG(st.st_mode) ||
      st.st_dev!=device || st.st_size<=0) return 99;
  auto dot=name.rfind('.');
  if (dot==std::string::npos) return 99;
  const char* ext=name.c_str()+dot;
  if (strcasecmp(ext,".jpg") && strcasecmp(ext,".jpeg") && strcasecmp(ext,".png")) return 99;
  if (standard<99) return standard;
  return name.substr(0,dot)==stem ? 20 : 30;
}
}
