// SPDX-License-Identifier: MIT
#pragma once
#include "FileOperation.h"
#include <atomic>

namespace Listi {
struct CopyRuleRow {
  std::string source, destination, result;
};
struct CopyRulePreview {
  std::atomic<bool> closed{false}, ready{false}, expired{false};
  std::vector<CopyRuleRow> rows;
  std::string error;
};
struct CopyPairRevision {
  struct stat source{}, destination{};
};
// Executed on the blocked copy worker. Never invoke a decision or mutate the job.
void InspectCopyConflicts(const Job &, const std::string &activeRoot, const CopyConflict &,
    const CopyPairRevision &, const std::map<std::string, CopyPairRevision> &roots,
    const std::function<EntryOutcome(const std::string &)> &pending,
    const std::function<bool(const std::string &, const std::string &, const struct stat &)> &merge,
    const std::function<bool()> &proceed, CopyRulePreview &);
void ShowCopyRulePreview(std::shared_ptr<CopyRulePreview>);
}
