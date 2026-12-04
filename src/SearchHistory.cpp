// SPDX-License-Identifier: MIT
#include "SearchHistory.h"
#include "ApplicationServices.h"
#include "MessageStore.h"
#include "StoredFields.h"
#include <Application.h>
#include <algorithm>
#include <mutex>

namespace Listi {
namespace {
std::mutex writer;
const char *const file = "Listi_search_history";
void Save(const SearchHistory &history) {
  BMessage store('sh01');
  CheckStoredField(store.AddBool("enabled", history.enabled));
  for (const auto &entry : history.entries)
    CheckStoredField(store.AddMessage("criteria", &entry));
  SaveMessageStore(SettingsPath(file).String(), store);
  be_app->PostMessage(kSearchHistoryChanged);
}
}
SearchHistory SearchHistory::Read() {
  auto store = LoadMessageStore(SettingsPath(file).String(), true);
  SearchHistory history;
  if (store.what == 'none')
    return history;
  if (store.what != 'sh01' || store.FindBool("enabled", &history.enabled) != B_OK)
    throw std::runtime_error("Cannot read search history.");
  const auto count = StoredCount(store, "criteria", Limit);
  for (int32 i = 0; i < count; ++i)
    history.entries.push_back(StoredItem(store, "criteria", i));
  return history;
}
bool SearchHistory::Contains(const BMessage &criteria) const {
  for (const auto &entry : entries)
    if (entry.HasSameData(criteria, true, true))
      return true;
  return false;
}
SavedSearch SearchHistory::Decode(const BMessage &criteria) {
  SavedSearch entry{criteria.GetString("name", ""), SearchRequest::ReadCriteria(criteria),
                    criteria.GetBool("live", false)};
  if (!entry.request.secondRoot.empty() && entry.live)
    throw std::runtime_error("A recent two-folder search cannot be live.");
  return entry;
}
void SearchHistory::SetEnabled(bool value) {
  std::lock_guard<std::mutex> lock(writer);
  auto history = Read();
  history.enabled = value;
  Save(history);
}
void SearchHistory::Clear() {
  std::lock_guard<std::mutex> lock(writer);
  auto history = Read();
  history.entries.clear();
  Save(history);
}
void SearchHistory::Record(const SavedSearch &search) {
  std::lock_guard<std::mutex> lock(writer);
  auto history = Read();
  if (!history.enabled)
    return;
  BMessage criteria;
  // Keep the envelope of old Recent entries but allow the common search
  // criteria to include a second folder here, unlike a named saved search.
  if ((!search.request.secondRoot.empty() && search.live) ||
      criteria.AddString("name", search.name.c_str()) != B_OK ||
      criteria.AddBool("live", search.live) != B_OK ||
      !search.request.WriteCriteria(criteria))
    throw std::runtime_error("Cannot record complete search criteria.");
  auto &entries = history.entries;
  entries.erase(std::remove_if(entries.begin(), entries.end(), [&](const BMessage &entry) {
    return entry.HasSameData(criteria, true, true);
  }), entries.end());
  entries.insert(entries.begin(), criteria);
  if (entries.size() > Limit)
    entries.pop_back();
  Save(history);
}
}
