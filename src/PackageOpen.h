// SPDX-License-Identifier: MIT
#pragma once
#include "FileOperation.h"
#include "VirtualFile.h"
#include <cstdlib>
#include <strings.h>
#include <unistd.h>

namespace Listi {
inline bool IsPackageDocument(const std::string &path) {
  const auto location = ParseLocation(path);
  if (!location.Local() && !location.Archive())
    return false;
  const auto &name = location.path;
  return name.size() >= 5 && !strcasecmp(name.c_str() + name.size() - 5, ".hpkg");
}

// The viewer consumes its ref asynchronously. On success keep the private
// copy in the system temporary directory, independent of Listi's lifetime.
template<class Viewer>
void OpenArchivedPackage(const std::string &path, const std::string &version, Viewer view) {
  const auto location = ParseLocation(path);
  if (!location.Archive() || version.empty())
    throw std::runtime_error("Reload the archive and select the package again.");
  TransferControl control;
  control.archiveVersion = &version;
  FileEntry member;
  if (!StatArchive(location, member, control) || member.directory || member.link)
    throw std::runtime_error("Only a regular package file can be opened.");
  char directory[] = "/tmp/listi-package-XXXXXX";
  if (!mkdtemp(directory))
    throw std::runtime_error("Cannot create a private temporary package directory.");
  const auto file = Join(directory, member.name);
  try {
    Job copy{Action::Copy, {path}, directory};
    copy.expectedArchiveSets.emplace(location.archive, version);
    Hooks hooks;
    hooks.privateStaging = true;
    const auto result = Run(copy, hooks);
    if (!result.errors.empty())
      throw std::runtime_error(result.errors.front());
    struct stat st;
    if (result.completed != 1 || result.cancelled || lstat(file.c_str(), &st) ||
        !S_ISREG(st.st_mode) || chmod(file.c_str(), 0600))
      throw std::runtime_error("Cannot prepare the selected package for viewing.");
    view(file);
  } catch (...) {
    unlink(file.c_str());
    rmdir(directory);
    throw;
  }
}
}
