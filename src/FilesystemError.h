// SPDX-License-Identifier: MIT
#pragma once
#include <cstring>
#include <stdexcept>
#include <string>
#include <sys/types.h>

namespace Listi {
// Keep the syscall's endpoint and status separate from the human-facing
// context. An identity mismatch on a successful stat is not an I/O failure.
class FilesystemError : public std::runtime_error {
public:
  FilesystemError(const std::string &path, int error, dev_t device = -1,
                  const std::string &context = {})
      : std::runtime_error((context.empty() ? path : context) + ": " + strerror(error)),
        path(path), error(error), device(device) {}
  const std::string path;
  const int error;
  const dev_t device;
};
} // namespace Listi
