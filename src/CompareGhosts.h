// SPDX-License-Identifier: MIT
#pragma once
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <sys/types.h>
#include <utility>
#include <vector>

namespace Listi {
// Display suggestions only. Never make a PaneEntry or file-operation input
// from a name missing in the destination.
struct MissingInFolder {
  dev_t device;
  ino_t node;
  std::vector<std::string> names; // A trailing slash denotes a source directory.
};
using CompareGhosts = std::map<std::string, MissingInFolder>;
using GhostSnapshot = std::shared_ptr<const CompareGhosts>;
using GhostPublisher = std::function<void(GhostSnapshot)>;

// The compare window publishes; the pane and its reader take immutable
// snapshots. An older dialog cannot restore results after a new one opens.
class GhostFeed {
public:
  int64_t Begin() {
    std::lock_guard<std::mutex> guard(lock);
    plan.reset();
    owner = ++version;
    return owner;
  }
  bool Publish(int64_t sender, GhostSnapshot next) {
    std::lock_guard<std::mutex> guard(lock);
    if (sender != owner || plan == next) return false;
    plan = std::move(next);
    ++version;
    return true;
  }
  std::pair<int64_t, GhostSnapshot> Read() const {
    std::lock_guard<std::mutex> guard(lock);
    return {version, plan};
  }
private:
  mutable std::mutex lock;
  GhostSnapshot plan;
  int64_t owner = 0, version = 0;
};
}
