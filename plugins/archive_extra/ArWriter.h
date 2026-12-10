// SPDX-License-Identifier: MIT
#pragma once

#include "ArReader.h"

namespace Listi {
void ArCreate(int outputFd, const std::vector<std::string> &sources, bool bsd,
              const Hooks &);
} // namespace Listi
