// SPDX-License-Identifier: MIT
#pragma once
#include "ReadWorker.h"
#include "ScanRows.h"
#include <string>
#include <Messenger.h>
#include <atomic>
#include <memory>
namespace Listi {
constexpr uint32 kSearchStart = 'ssrt', kSearchStop = 'sstp',
                 kSearchRows = 'shit', kSearchDone = 'sfin',
                 kSearchBegin = 'sbeg';
// A delivered prefix does not prove the absence of the other matches.
inline std::string SearchSnapshotIssue(const BMessage &done, const ScanRows &rows) {
  std::string issue = done.GetString("error", "");
  if (issue.empty()) {
    if (done.GetBool("cancelled", false))
      issue = "Search interrupted.";
    else if (!rows.Complete(done))
      issue = "Not all result rows were delivered.";
    else if (done.GetBool("limited", false))
      issue = "Search limit reached.";
  }
  if (done.GetInt64("skipped", 0)) {
    const char *detail = done.GetString("firstSkipped", "");
    if (*detail) {
      if (!issue.empty()) issue += ' ';
      issue += std::string("First skipped: ") + detail;
    } else if (issue.empty()) {
      issue = "Some entries were skipped.";
    }
  }
  return issue;
}
// The caller invalidates generation before Stop or Quit, interrupting scans.
ReadWorker *NewSearchWorker(BMessenger target,
                         std::shared_ptr<std::atomic<int64>> generation,
                         std::shared_ptr<std::atomic<int64>> failedSerial = {});
}
