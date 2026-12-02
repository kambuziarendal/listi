// SPDX-License-Identifier: MIT
#pragma once
#include "FileOperation.h"

namespace Listi {
struct CopyCheckReport {
  std::string summary, scope, details;
};
// An observation only. No result from this check is accepted by the copy worker.
CopyCheckReport CheckLocalCopy(const Job &job, const std::function<void()> &checkpoint);
}
