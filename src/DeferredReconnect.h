// SPDX-License-Identifier: MIT
#pragma once

#include <cstdint>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>

namespace Listi {
struct ReconnectedDestination {
  int32_t device;
  std::string folder;
};

struct DeferredReconnect {
  std::optional<ReconnectedDestination> destination;
  std::string error;

  bool Ready() const { return destination.has_value() || !error.empty(); }
};

// Probe the entire roster before binding this job to one mount. The caller
// supplies the native identity/path verification and the owner cancellation.
template<class NextMount, class ReturningFolder, class StillWaiting>
std::optional<ReconnectedDestination> FindReconnectedDestination(
    NextMount nextMount, ReturningFolder returningFolder, StillWaiting stillWaiting) {
  std::optional<ReconnectedDestination> result;
  while (stillWaiting()) {
    const auto device = nextMount();
    if (!device) return result;
    auto folder = returningFolder(*device);
    if (!folder) continue;
    if (result)
      throw std::runtime_error("More than one mounted volume matches this backup disk.");
    result = ReconnectedDestination{*device, std::move(*folder)};
  }
  return std::nullopt;
}
// Revalidate after dispatch and again after potentially long read-only
// source verification, before the transfer runner can start writing.
template<class ReturningFolder, class VerifySources>
void RevalidateReconnectedDestination(int32_t device, const std::string &folder,
                                      ReturningFolder returningFolder, VerifySources verifySources) {
  const auto check = [&] {
    const auto returned = returningFolder(device);
    if (!returned || *returned != folder)
      throw std::runtime_error("Backup disk changed again before the deferred copy started.");
  };
  check();
  verifySources();
  check();
}
} // namespace Listi
