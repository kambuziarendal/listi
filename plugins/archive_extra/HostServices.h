// SPDX-License-Identifier: MIT
// What the writers borrow from Listi. HostServices.cpp forwards to the plugin
// API; the writer unit tests link a direct implementation instead.
#pragma once
#include "FileOperation.h"
#include <string>
#include <sys/types.h>
#include <vector>

namespace Listi {
ssize_t HostWriteStaging(int fd, const void *data, size_t size);

class HostScratch {
  void *handle;
public:
  explicit HostScratch(const char *prefix);
  ~HostScratch();
  HostScratch(const HostScratch &) = delete;
  std::string path;
};

class HostFrozenSources {
  void *handle;
public:
  HostFrozenSources(const std::vector<std::string> &sources, const Hooks &);
  ~HostFrozenSources();
  HostFrozenSources(const HostFrozenSources &) = delete;
  void Verify() const;
};

void HostStageCopy(const std::vector<std::string> &sources, const std::string &destination,
                   const Hooks &);
}
