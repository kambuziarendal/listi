// SPDX-License-Identifier: MIT
#pragma once
#include "FileOperation.h"
#include <algorithm>
#include <deque>

namespace Listi {
enum class HistoryDirection { Forward, Undo, Redo };

// The queue is the sole writer. A step contains only the inverse of changes
// the worker actually verified, never a copy of an original user request.
class FileActionHistory {
public:
  const Job *Next(HistoryDirection direction, size_t *total = nullptr, int64_t *serial = nullptr) const {
    const auto &steps = direction == HistoryDirection::Undo ? undo : redo;
    if (direction == HistoryDirection::Forward || steps.empty())
      return nullptr;
    const auto &step = steps.back();
    if (total) *total = step.total;
    if (serial) *serial = step.serial;
    return &step.job;
  }

  void AdoptRestartUndo(Job job) {
    if (!undo.empty() || !redo.empty()) return;
    Step next;
    next.total = job.sources.size();
    next.serial = ++serial;
    next.job = std::move(job);
    undo.push_back(std::move(next));
  }

  bool CanReclaimPin() const {
    return std::any_of(redo.begin(), redo.end(), OwnsLocalStep) ||
           std::any_of(undo.begin(), undo.end(), OwnsLocalStep);
  }

  // Invoked only after a new ordinary file edit has succeeded, when the
  // caller can turn one of this window's existing reservations into its own.
  std::shared_ptr<PreviewPinBudget> ReclaimPin() {
    for (auto *steps : {&redo, &undo}) {
      for (auto i = steps->begin(); i != steps->end(); ++i) {
        if (OwnsLocalStep(*i)) {
          if (auto budget = TakeFileHistoryBudget(*i->job.localHistory)) {
            steps->erase(i);
            return budget;
          }
        }
      }
    }
    return {};
  }

  void Finish(HistoryDirection direction, const Job &performed, Result &result) {
    if (result.bulkRenameRecoveryNeeded) {
      // Entry locations may be uncertain. Don't offer either side of the old timeline.
      undo.clear();
      redo.clear();
      return;
    }
    const bool forward = direction == HistoryDirection::Forward;
    const bool changed = result.completed || result.copiedInsteadOfMoved ||
                         result.retainedMoveCopy || result.NeedsRecoveryAttention() ||
                         !result.firstUnconfirmedStage.empty();
    auto &consumed = direction == HistoryDirection::Undo ? undo : redo;
    if (!changed) {
      // A preflight refusal did nothing: the user can remove the conflict
      // and explicitly retry. A rollback after capture can change identities.
      if (!forward && result.localHistoryConsumed && !consumed.empty())
        consumed.pop_back();
      return;
    }
    Step next;
    next.total = result.completed + result.copiedInsteadOfMoved;
    if (result.bulkRenameUndo) {
      next.job = std::move(*result.bulkRenameUndo);
      if (performed.action == Action::BulkRename)
        next.before = performed.bulkSourceStamps;
      else
        for (const auto &source : performed.bulkFingerprints)
          next.before.emplace(source.first, source.second.rootStamp);
    } else if (result.localHistoryUndo && !result.localHistoryUndo->rows.empty()) {
      next.job.action = performed.action;
      next.job.localHistory = std::move(result.localHistoryUndo);
      for (const auto &row : next.job.localHistory->rows) {
        next.job.sources.push_back(row.source);
        next.before.emplace(row.target, row.priorStamp);
      }
    }

    if (forward)
      redo.clear();
    else if (!consumed.empty()) {
      next.total = consumed.back().total;
      auto before = std::move(consumed.back().before);
      consumed.pop_back();
      // Returning a file to its former name can change its ctime or even
      // republish a new inode on BFS. Rebind only our own proven transition.
      if (!next.job.sources.empty())
        Rebind(consumed, before, next.job);
    }
    if (next.job.sources.empty())
      return;
    auto &destination = direction == HistoryDirection::Undo ? redo : undo;
    if (destination.size() == 10)
      destination.pop_front();
    next.serial = ++serial;
    destination.push_back(std::move(next));
  }

private:
  struct Step {
    Job job;
    size_t total = 0;
    int64_t serial = 0;
    // Exact pre-action revisions by original path, for dependency handoff.
    std::map<std::string, std::string> before;
  };

  static bool OwnsLocalStep(const Step &step) {
    return step.job.localHistory && step.job.localHistory.unique();
  }

  struct Restored {
    NodeIdentity parent, node;
    const BulkRenameGuard *guard;
    const std::string *previous;
  };
  static bool Matches(const Restored &restored, const NodeIdentity &parent,
                      const BulkRenameGuard &old) {
    return parent.device == restored.parent.device && parent.inode == restored.parent.inode &&
           !old.rootStamp.empty() && old.rootStamp == *restored.previous &&
           (old.contents.empty() || restored.guard->contents.empty() ||
            old.contents == restored.guard->contents);
  }
  static void Rebind(std::deque<Step> &pending, const std::map<std::string, std::string> &before,
                     const Job &verified) {
    if (pending.empty())
      return;
    std::map<std::string, Restored> restored;
    const auto remember = [&](const std::string &path, NodeIdentity parent, NodeIdentity node,
                              const BulkRenameGuard &guard) {
      auto previous = before.find(path);
      if (previous != before.end() && node.device >= 0 && !guard.rootStamp.empty())
        restored.emplace(path, Restored{parent, node, &guard, &previous->second});
    };
    if (verified.localHistory) {
      for (const auto &row : verified.localHistory->rows)
        remember(row.source, row.sourceParent, row.sourceIdentity, row.guard);
    } else {
      for (const auto &entry : verified.bulkFingerprints) {
        auto node = verified.expectedSources.find(entry.first);
        if (node != verified.expectedSources.end())
          remember(entry.first, verified.expectedDestination, node->second, entry.second);
      }
    }
    for (auto &step : pending) {
      if (step.job.localHistory) {
        for (auto &row : step.job.localHistory->rows) {
          auto match = restored.find(row.source);
          if (match != restored.end() && Matches(match->second, row.sourceParent, row.guard))
            RebindLocalHistorySource(row, *match->second.guard);
        }
      } else {
        for (auto &entry : step.job.bulkFingerprints) {
          auto match = restored.find(entry.first);
          if (match != restored.end() && Matches(match->second, step.job.expectedDestination, entry.second)) {
            entry.second.rootStamp = match->second.guard->rootStamp;
            step.job.expectedSources.at(entry.first) = match->second.node;
          }
        }
      }
    }
  }
  int64_t serial = 0;
  std::deque<Step> undo, redo;
};
} // namespace Listi
