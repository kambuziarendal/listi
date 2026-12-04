// SPDX-License-Identifier: MIT
#pragma once
#include "SavedSearches.h"

namespace Listi {
constexpr uint32 kSearchHistoryChanged = 'shch';
struct SearchHistory {
  static constexpr size_t Limit = 12;
  bool enabled = false;
  std::vector<BMessage> entries; // Newest first; criteria only.
  static SearchHistory Read();
  static void SetEnabled(bool enabled);
  static void Clear();
  static void Record(const SavedSearch &search);
  static SavedSearch Decode(const BMessage &criteria);
  bool Contains(const BMessage &criteria) const;
};
}
