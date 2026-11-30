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
  const std::string error = done.GetString("error", "");
  if (!error.empty()) return error;
  if (done.GetBool("cancelled", false)) return "Search interrupted.";
  if (!rows.Complete(done)) return "Not all result rows were delivered.";
  if (done.GetBool("limited", false)) return "Search limit reached.";
  if (done.GetInt64("skipped", 0)) return "Some entries were skipped.";
  return {};
}
// The caller invalidates generation before Stop or Quit, interrupting scans.
ReadWorker *NewSearchWorker(BMessenger target,
                         std::shared_ptr<std::atomic<int64>> generation,
                         std::shared_ptr<std::atomic<int64>> failedSerial = {});
}
