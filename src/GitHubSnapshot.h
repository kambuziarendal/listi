// SPDX-License-Identifier: MIT
#pragma once
#include "GitHubEpoch.h"
#include <map>
#include <mutex>

namespace Listi {
// Metadata from requests made for browsing, comparing or copying. No tokens,
// member names, additional requests or persistent cache.
struct GitHubSnapshot {
  std::string repository, headTree;
  uint64_t epoch = 0, purge = 0, revision = 0;
};
class GitHubObservations {
  struct Repository {
    std::string head;
    uint64_t revision = 0;
  };
  inline static std::mutex lock;
  inline static std::map<std::string, Repository> repos;
  static std::string Key(std::string repo) {
    for (char &c : repo) if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
    return repo;
  }
public:
  inline static std::atomic<uint64_t> changes{0}, privatePurge{0};
  static void Reset() {
    std::lock_guard<std::mutex> guard(lock);
    repos.clear();
    ++changes;
  }
  static GitHubSnapshot SawHead(const std::string &repo, uint64_t epoch, uint64_t purge,
                                const std::string &head) {
    std::lock_guard<std::mutex> guard(lock);
    if (epoch != gitHubEpoch.load() || purge != privatePurge.load()) return {};
    auto key = Key(repo);
    auto &state = repos[key];
    if (state.head != head) {
      state.head = head;
      state.revision = ++changes;
    }
    return {key, head, epoch, purge, state.revision};
  }
  static bool Current(const GitHubSnapshot &snapshot) {
    std::lock_guard<std::mutex> guard(lock);
    if (!snapshot.revision || snapshot.epoch != gitHubEpoch.load() || snapshot.purge != privatePurge.load())
      return false;
    auto found = repos.find(snapshot.repository);
    return found != repos.end() && found->second.revision == snapshot.revision;
  }
  // A failed listing makes the old snapshot uncertain. A denied authenticated
  // request additionally clears previously displayed private UI, but a first
  // unsuccessful open must still show its ordinary error in the requesting pane.
  static void Failed(const std::string &repo, uint64_t epoch, bool lostAccess = false,
                     bool accountWide = false) {
    std::lock_guard<std::mutex> guard(lock);
    if (epoch != gitHubEpoch.load()) return;
    auto found = repos.find(Key(repo));
    // Only successful HEAD reads create records. A proven access loss clears
    // private repository identifiers and notifies even if an earlier transient
    // failure had already invalidated this particular HEAD.
    if (lostAccess && (accountWide ? !repos.empty() : found != repos.end())) {
      repos.clear();
      ++privatePurge;
      ++changes;
    } else if (found != repos.end() && !found->second.head.empty()) {
      found->second.head.clear();
      found->second.revision = ++changes;
    }
  }
};
}
