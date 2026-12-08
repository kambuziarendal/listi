// SPDX-License-Identifier: MIT
#pragma once
#include "FileOperation.h"

namespace Listi {
// One first-window owner, same boot, clean close only. Never load activity reports.
class RestartRename {
public:
  RestartRename() = default;
  RestartRename(const RestartRename &) = delete;
  RestartRename &operator=(const RestartRename &) = delete;
  ~RestartRename();
  std::optional<Job> Take(const std::string &file);
  void Save(const Job &verified);
private:
  std::string path;
  int lock = -1;
};
}
