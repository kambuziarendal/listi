// SPDX-License-Identifier: MIT
#pragma once
#include <atomic>
#include <cstdint>
#include <stdexcept>
#include <string>

namespace Listi {
// Panel selections and queued copies must not inherit authority from a new login.
inline std::atomic<uint64_t> gitHubEpoch{1}, gitHubLastLogout{0};
inline std::string GitHubRowSuffix() { return ":" + std::to_string(gitHubEpoch.load()); }
inline void CheckGitHubRow(const std::string &id) {
  if (id.size() <= 40 || id.compare(40, std::string::npos, GitHubRowSuffix()) != 0)
    throw std::runtime_error("GitHub account changed. Reload the repository and select again.");
}
inline bool GitHubPath(const std::string &path) { return path.rfind("https://github.com/", 0) == 0; }
}
