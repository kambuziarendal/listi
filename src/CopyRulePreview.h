// SPDX-License-Identifier: MIT
#pragma once
#include "FileOperation.h"
#include <atomic>
#include <mutex>

class BMessenger;
class BMessage;

namespace Listi {
enum class CopyRule { Identical, DestinationNewer, DestinationLarger, DestinationSmaller };
inline bool IsSizeRule(CopyRule rule) {
  return rule == CopyRule::DestinationLarger || rule == CopyRule::DestinationSmaller;
}
struct CopyRuleLabels {
  const char *title, *apply, *matched, *summary, *detail;
};
const CopyRuleLabels &LabelsFor(CopyRule);
struct CopyRuleRow {
  std::string source, destination, result;
  off_t sourceBytes = -1, destinationBytes = -1;
};
struct CopyPairRevision {
  struct stat source{}, destination{};
};
struct CopyRulePins;
struct CopyRuleMatch {
  CopyRule rule;
  std::string destination, sourceDigest, destinationDigest;
  CopyPairRevision revision;
  std::shared_ptr<const CopyRulePins> pins;
  bool keepBoth = false;
};
using CopyRuleMatches = std::map<std::string, CopyRuleMatch>;
struct CopyRulePreview {
  explicit CopyRulePreview(CopyRule value = CopyRule::Identical) : rule(value) {}
  const CopyRule rule;
  std::atomic<bool> closed{false}, ready{false}, expired{false};
  std::vector<CopyRuleRow> rows;
  std::string error;
  size_t matchCount = 0;
  struct NotTested {
    size_t count = 0;
    std::string firstPath;
    void Record(const std::string &path) {
      if (count++ == 0) firstPath = path;
    }
  };
  NotTested noDestination, notPending;
  void Offer(CopyRuleMatches);
  bool Accept(bool keepBoth = false);
  CopyRuleMatches TakeMatches();
  void Close();
  void Expire();
private:
  std::mutex mutex;
  CopyRuleMatches matches;
  bool accepted = false;
};
bool StillMatchesCopyRule(const std::string &source, const CopyRuleMatch &,
                          const std::function<bool()> &proceed);
bool CopyRuleStageMatches(int fd, const CopyRuleMatch &, const std::function<bool()> &proceed);
// Executed on the blocked copy worker. Never invoke a decision or mutate the job.
void InspectCopyConflicts(const Job &, const std::string &activeRoot, const CopyConflict &,
    const CopyPairRevision &, const std::map<std::string, CopyPairRevision> &roots,
    const std::function<EntryOutcome(const std::string &)> &pending,
    const std::function<bool(const std::string &, const std::string &, const struct stat &)> &merge,
    const std::function<bool()> &proceed, CopyRulePreview &, CopyRuleMatches *matches = nullptr);
void ShowCopyRulePreview(std::shared_ptr<CopyRulePreview>, const BMessenger &, const BMessage &);
}
