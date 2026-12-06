// SPDX-License-Identifier: MIT
#pragma once
#include "SearchFilters.h"
#include <cstdint>
#include <functional>
#include <string>
class BQuery;
namespace Listi {
struct SearchRequest {
  std::string root, expression;
  bool predicate = false, includeTrash = false;
  size_t resultLimit = 5000, visitLimit = 250000;
  SearchFilters filters;
  bool flat = false; // Recursive regular files with a root-relative parent.
  bool indexedName = false; // Literal filename fragment on a query-capable volume.
  bool recentlyModified = false; // One-shot seven-day snapshot, newest first.

  // BQuery has no recursive-folder scope. Bound full-volume candidates
  // independently of entries examined inside the selected folder.
  size_t volumeVisitLimit = 1000000;
  bool content = false; // Literal, case-sensitive bytes in ordinary local files.
  std::string secondRoot; // Optional local scope for a non-live name or content search.

  bool contentIndex = false; // Opt-in bounded persistent file signatures.

  // Shared by saved queries, Recent and worker messages; not execution limits or flat mode.
  bool ValidSecondRoot() const;
  bool WriteCriteria(BMessage &) const;
  static SearchRequest ReadCriteria(const BMessage &);
};
struct SearchHit {
  std::string path;
  int64_t device = -1, node = -1;
  std::string relativeFolder = {};
  int64_t size = 0, modified = 0;
  long modifiedNanoseconds = 0;
};
struct SearchSummary {
  size_t visited = 0, matched = 0, skipped = 0;
  bool cancelled = false, limited = false, capped = false;
  std::string error;
  size_t volumeVisited = 0;
  bool recentIndex = false;
  std::string firstSkipped; // Bounded display text, not a path for lookup.
  size_t indexRuledOut = 0, indexBuilt = 0, odtExtractions = 0;
  void RecordSkip(const std::string &path, const char *reason, int errorCode = 0);
};
// Read-only snapshot. Callbacks execute on the caller's worker, never a UI thread.
// Returning false from deliver stops the search; it never silently drops rows.
SearchSummary SearchFiles(const SearchRequest &,
                          const std::function<bool()> &proceed,
                          const std::function<bool(const SearchHit &)> &deliver,
                          BQuery *liveQuery = nullptr);
bool SameSearchEntry(const SearchHit &);
} // namespace Listi
