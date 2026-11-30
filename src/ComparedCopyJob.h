// SPDX-License-Identifier: MIT
#pragma once
#include "FileOperation.h"

namespace Listi {
// Single local regular file, copied to an unused name. The synchronous
// worker checks this revision in addition to its ordinary publication guards.
Result RunComparedCopy(const Job &, const Hooks &, const struct stat &revision);
}
