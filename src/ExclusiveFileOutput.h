// SPDX-License-Identifier: MIT
#pragma once
#include <functional>
#include <stdexcept>
#include <string>
#include <sys/types.h>

namespace Listi {
struct OutputAlreadyExists : std::runtime_error {
  using std::runtime_error::runtime_error;
};

// The name was claimed but its final state or durability is uncertain.
struct OutputNotConfirmed : std::runtime_error {
  using std::runtime_error::runtime_error;
};

void WriteOutputBytes(int fd, const char *data, size_t size);

// Reserve a new leaf in the pinned folder. Before success, flush both the
// output and the folder, and verify that the destination still names them.
void SaveExclusiveFile(int folder, const std::string &name, mode_t mode,
                       const std::function<void(int)> &write,
                       const std::function<void()> &verifyFolder,
                       const std::function<int(const std::function<int()> &)> &authorizeClaim = {});
}
