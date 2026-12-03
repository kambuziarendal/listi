// SPDX-License-Identifier: MIT
#pragma once
#include <atomic>
namespace Listi {
// App publishes the shared preference; media workers never read window-owned Preferences.
inline std::atomic<bool> embeddedPlaybackEnabled{true};
}
