// SPDX-License-Identifier: MIT
#pragma once

#include <Directory.h>
#include <Entry.h>
#include <Path.h>
#include <Volume.h>
#include <fs_info.h>
#include <cstring>
#include <string>
#include <strings.h>

namespace Listi {
// A hard failure can quarantine this mount. This does not imply that its
// physical device is known: fuse-exfat supplies neither a devnode nor R.
inline bool IsWatchableVolume(const fs_info &info) {
  return (info.flags & B_FS_IS_REMOVABLE) != 0 ||
         std::strncmp(info.device_name, "/dev/disk/usb/", 14) == 0 ||
         (!strcasecmp(info.fsh_name, "userlandfs") &&
          !std::strcmp(info.volume_name, "fuse-exfat Volume") &&
          !(info.flags & B_FS_HAS_ATTR));
}

inline bool IsFixedLocalBfs(const fs_info &info) {
  return !std::strcmp(info.fsh_name, "bfs") && !(info.flags & B_FS_IS_SHARED) &&
      !(info.flags & B_FS_IS_REMOVABLE) && std::strncmp(info.device_name, "/dev/disk/", 10) == 0 &&
      std::strncmp(info.device_name, "/dev/disk/usb/", 14) != 0;
}

// Capture while healthy. Never discover a mount root by walking a path that
// has just returned an I/O error. The caller retains the device ID separately.
inline std::string CaptureMountRoot(dev_t device) {
  BDirectory root;
  BEntry entry;
  BPath path;
  if (BVolume(device).GetRootDirectory(&root) == B_OK &&
      root.GetEntry(&entry) == B_OK && entry.GetPath(&path) == B_OK &&
      path.Path() && path.Path()[0] == '/' && path.Path()[1] != '\0')
    return path.Path();
  return {};
}
} // namespace Listi
