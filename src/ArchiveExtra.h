// SPDX-License-Identifier: MIT
// Core side of the optional listi_archive_extra writers.
#pragma once
#include "FileOperation.h"
#include <cstdint>
#include <string>
#include <vector>

namespace Listi {
// Why the extra formats are not offered; empty when the add-on is usable.
std::string ArchiveExtraNotice();
// ListiArchiveFeature bits, or zero when the package is not installed.
uint32_t ArchiveExtraFeatures(const std::string &format);
// Throws with installation advice when the package cannot write this format.
void RequireArchiveExtra(const std::string &format);
void ArchiveExtraCreate(int output, const std::string &format,
                        const std::vector<std::string> &sources, int level, const Hooks &);
void ArchiveExtraValidateEdit(const std::string &format, int input, const Hooks &);
}
