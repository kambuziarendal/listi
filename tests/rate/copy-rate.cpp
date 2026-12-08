// SPDX-License-Identifier: MIT
#include "CopyRate.h"
#include <cassert>

int main() {
  Listi::CopyRateSampler first(7), second(9);
  // The clock is measured in active microseconds; bytes are actual payload
  // blocks, not an estimate, file size, or a reported percentage.
  first.BeginFile(7, 100000);
  first.Written(500, 200000);
  assert(first.History().count == 0);
  first.Written(500, 350000);
  assert(first.History().values[0] == 4000); // 1,000 bytes / 0.25 seconds
  assert(second.History().count == 0);

  // File publication, scanning and waits before the next file add no time.
  first.BeginFile(7, 8000000);
  first.Written(80, 8010000);
  first.BeginFile(7, 8500000);
  first.Written(20, 8540000);
  first.Flush();
  assert(first.History().count == 2 && first.History().values[1] == 2000);

  // A nested mount (or an unsupported source) cannot feed the selected graph.
  first.BeginFile(9, 9000000);
  first.Written(900000, 9250000);
  first.Flush();
  second.BeginFile(9, 0);
  second.Written(1000000, 500000);
  assert(second.History().count == 1 && second.History().values[0] == 2000000);
  assert(first.History().count == 2);

  Listi::CopyRateSampler empty(7);
  empty.BeginFile(7, 100);
  empty.Flush(); // skipped/empty/cancelled before the first timed write
  assert(empty.History().count == 0);
  empty.Written(100, 100);
  empty.Flush(); // no measurable elapsed time
  assert(empty.History().count == 0);

  Listi::CopyRateSampler idle(7);
  idle.BeginFile(7, 100);
  idle.Written(0, 250100); // a timed observation with no bytes, not missing data
  assert(idle.History().count == 1 && idle.History().values[0] == 0);

  // Completed or interrupted short copies retain only observed samples.
  first.BeginFile(7, 10000000);
  for (size_t i = 1; i <= Listi::CopyRateHistory::Capacity + 1; ++i)
    first.Written(i, 10000000 + i * 250000);
  assert(first.History().count == Listi::CopyRateHistory::Capacity);
  assert(first.History().values.front() == 8);
  assert(first.History().values.back() == (Listi::CopyRateHistory::Capacity + 1) * 4);
}
