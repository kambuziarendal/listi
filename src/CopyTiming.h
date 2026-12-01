// SPDX-License-Identifier: MIT
#pragma once
#include <cstdint>
#include <optional>
#include <string>

namespace Listi {
// Only the queue worker reads or writes settings. Window updates consult the
// in-memory snapshot, keyed by Haiku's mount ID, never by folder or disk label.
void LoadCopyTimings();
void RememberCopyTiming(int32_t device, int64_t deliveredBytes, int64_t activeUsecs);
std::string RoughCopyTime(int32_t device, std::optional<uint64_t> selectedBytes);
}
