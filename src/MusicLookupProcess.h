// SPDX-License-Identifier: MIT
#pragma once

#include <atomic>
#include <string>

namespace Listi {

struct MusicLookupReply {
  std::string json;
  bool successful;
};

// The helper receives the request on stdin, never via argv or the environment.
MusicLookupReply RunMusicLookup(const std::string &python, const std::string &helper,
                                const std::string &request, const std::atomic<bool> &cancel);

} // namespace Listi
