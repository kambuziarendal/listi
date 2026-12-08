// SPDX-License-Identifier: MIT
#pragma once
#include <Application.h>
#include <Entry.h>
#include <Path.h>
#include <Roster.h>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <unistd.h>

namespace Listi {
// Resolve relative to the running application, never the viewed album or cwd.
inline std::string MusicHelperPath(const char *name) {
  app_info info;
  BPath path;
  if (!be_app || be_app->GetAppInfo(&info) != B_OK ||
      BEntry(&info.ref, true).GetPath(&path) != B_OK)
    throw std::runtime_error("Could not locate Listi's installed music helper.");
  const auto directory = std::filesystem::path(path.Path()).parent_path();
  const auto installed = directory.parent_path() / "lib/listi" / name;
  if (access(installed.c_str(), R_OK) == 0) return installed;
  if (directory.filename().string().rfind("objects.", 0) == 0 &&
      directory.parent_path().filename() == "src")
    return directory.parent_path().parent_path() / "tools" / name;
  return installed;
}
}
