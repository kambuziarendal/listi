// SPDX-License-Identifier: MIT
#pragma once
#include <string>
#include <sys/stat.h>
namespace Listi {
inline std::string FileRevisionKey(const struct stat &s) {
  return std::to_string(s.st_dev) + ":" + std::to_string(s.st_ino) + ":" +
         std::to_string(s.st_size) + ":" + std::to_string(s.st_mtim.tv_sec) +
         ":" + std::to_string(s.st_mtim.tv_nsec) + ":" +
         std::to_string(s.st_ctim.tv_sec) + ":" +
         std::to_string(s.st_ctim.tv_nsec);
}
}
