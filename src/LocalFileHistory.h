// SPDX-License-Identifier: MIT
#pragma once
#include "DirectoryFinalization.h"
#include "FileOperation.h"
#include "ArchiveJobChecks.h"
#include "PreviewPinBudget.h"

namespace Listi {
class TransientHistoryBudget;
struct LocalHistoryPins {
  // Successive inverses share one reservation and swap these directories.
  std::shared_ptr<PreviewPinBudget> budget;
  std::shared_ptr<TransientHistoryBudget> transient;
  std::shared_ptr<PinnedDirectory> from, to;
  std::shared_ptr<ArchiveJobChecks::FD> file;
};
// Hold the original entry across an ordinary native rename. A missing receipt
// must never prevent the requested forward operation.
std::optional<LocalHistoryRow> BeginFileHistory(const std::string &source,
    const std::string &target, const struct stat &original,
    const PinnedDirectory &from, const PinnedDirectory &to, bool mayReclaim);
void FinishFileHistory(std::optional<LocalHistoryRow> &, const struct stat &original,
                       Result &result, const Hooks &hooks);
Result RunFileHistory(const Job &, const Hooks &);
}
