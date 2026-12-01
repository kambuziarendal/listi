// SPDX-License-Identifier: MIT
#pragma once
#include "FileOperation.h"
#include <fs_info.h>

namespace Listi {
inline constexpr int64_t kFat32FileLimit = 4294967295LL;
// A FAT driver name alone does not identify the format of this partition.
bool ConfirmFat32(const fs_info &volume, const NodeIdentity &backing);
std::string Fat32SizeProblem(const std::string &source, off_t size);
using Fat32Problem = std::function<void(const std::string &source, const std::string &target,
                                        const char *status, const std::string &detail)>;
void CheckFat32CopySelection(const Job &job, dev_t volume, const std::function<void()> &checkpoint,
                             const Fat32Problem &problem);
}
