// SPDX-License-Identifier: MIT
#include "StoredFields.h"
#include "SavedSearches.h"
#include "MessageStore.h"
#include <algorithm>
#include <stdexcept>
#include <utility>
namespace Listi {
bool SavedSearch::IsCollectionNameRule() const {
  return !live && !request.content && !request.predicate && !request.expression.empty() &&
         !request.filters.Active() && request.secondRoot.empty();
}

bool SavedSearch::IsCollectionSizeRule() const {
  if (live || request.content || request.predicate || !request.secondRoot.empty()) return false;
  const auto filters = CompileSearchFilters(request.filters);
  return (filters.minimum >= 0 || filters.maximum >= 0) && filters.extension.empty() &&
         !filters.fromDay && !filters.throughDay;
}

bool SavedSearch::WriteTo(BMessage &message) const {
  return request.ValidSecondRoot() && (!live || request.secondRoot.empty()) &&
         message.AddString("name", name.c_str()) == B_OK &&
         message.AddBool("live", live) == B_OK && request.WriteCriteria(message);
}

SavedSearch SavedSearch::FromMessage(const BMessage &message) {
  auto request = SearchRequest::ReadCriteria(message);
  const bool live = message.GetBool("live", false);
  if (live && !request.secondRoot.empty())
    throw std::runtime_error("A two-folder search cannot be live.");
  return {message.GetString("name", ""), std::move(request), live};
}

const SavedSearch *SavedSearches::Find(const std::string &name) const {
  for (const auto &item : items)
    if (item.name == name)
      return &item;
  return nullptr;
}
std::string SavedSearches::Put(SavedSearch item, bool replace) {
  auto first = item.name.find_first_not_of(" \t\r\n");
  item.name =
      first == std::string::npos
          ? ""
          : item.name.substr(first,
                             item.name.find_last_not_of(" \t\r\n") - first + 1);
  if (item.name.empty() || item.name.size() > 80 ||
      std::any_of(item.name.begin(), item.name.end(),
                  [](unsigned char c) { return c < 32 || c == 127; }))
    throw std::runtime_error(
        "Use a search name of 1 to 80 bytes without control characters.");
  const auto &r = item.request;
  if (!r.ValidSecondRoot() || (item.live && !r.secondRoot.empty()))
    throw std::runtime_error("A second folder requires a one-shot local name or content search.");
  auto filters = CompileSearchFilters(r.filters);
  if (r.root.empty() || r.root[0] != '/' ||
      r.root.size() >= B_PATH_NAME_LENGTH ||
      r.root.find('\0') != std::string::npos ||
      (r.expression.empty() && (r.predicate || r.content || !filters.active)) ||
      r.expression.size() > 4096 ||
      r.expression.find('\0') != std::string::npos ||
      (r.content && r.predicate) ||
      (item.live && !r.predicate))
    throw std::runtime_error(
        "Use a local folder and valid search criteria. Live results require BFS.");
  for (auto &old : items)
    if (old.name == item.name) {
      if (!replace)
        throw std::runtime_error("That search name is already in use.");
      old = std::move(item);
      return old.name;
    }
  if (replace)
    throw std::runtime_error("That saved search no longer exists.");
  if (items.size() >= Limit)
    throw std::runtime_error("Saved-search limit reached (64).");
  items.push_back(std::move(item));
  return items.back().name;
}
void SavedSearches::Remove(const std::string &name) {
  auto found = std::find_if(items.begin(), items.end(),
                            [&](const auto &i) { return i.name == name; });
  if (found == items.end())
    throw std::runtime_error("That saved search no longer exists.");
  items.erase(found);
}
void SavedSearches::ApplyEdit(const BMessage &request) {
  BMessage edit;
  if (request.FindMessage("edit", &edit) != B_OK)
    throw std::runtime_error("Missing saved-search edit.");
  auto item = Listi::SavedSearch::FromMessage(edit);
  BMessage expected;
  if (request.FindMessage("previous", &expected) == B_OK) {
    auto old = Find(expected.GetString("name", ""));
    BMessage actual;
    if (!old || !old->WriteTo(actual) || !actual.HasSameData(expected, true, true))
      throw std::runtime_error("This saved search changed in another window.");
  }
  if (edit.GetBool("remove", false))
    Remove(item.name);
  else
    Put(item, edit.GetBool("replace", false));
}
BMessage SavedSearches::Message() const {
  BMessage result;
  const bool twoFolders = std::any_of(items.begin(), items.end(), [](const auto &item) {
    return !item.request.secondRoot.empty();
  });
  // Older readers must not silently shorten a saved two-folder definition.
  CheckStoredField(result.AddInt32("version", twoFolders ? 3 : 2));
  for (const auto &item : items) {
    BMessage entry;
    if (!item.WriteTo(entry))
      throw std::runtime_error("Could not encode the complete saved search.");
    CheckStoredField(result.AddMessage("search", &entry));
  }
  return result;
}
SavedSearches SavedSearches::FromMessage(const BMessage &m) {
  const auto version = m.GetInt32("version", 0);
  if (version != 1 && version != 2 && version != 3)
    throw std::runtime_error("Unsupported saved-search format.");
  const auto count = StoredCount(m, "search", Limit);
  SavedSearches result;
  for (int32 i = 0; i < count; ++i) {
    BMessage entry;
    bool predicate, trash, live;
    if (m.FindMessage("search", i, &entry) != B_OK ||
        entry.FindBool("predicate", &predicate) != B_OK ||
        entry.FindBool("trash", &trash) != B_OK ||
        entry.FindBool("live", &live) != B_OK)
      throw std::runtime_error("Invalid saved search.");
    if (version >= 2 && !entry.HasMessage("filters"))
      throw std::runtime_error("Missing saved file filters.");
    result.Put(SavedSearch::FromMessage(entry), false);
  }
  return result;
}
SavedSearches SavedSearches::Load(const std::string &file) {
  auto message = LoadMessageStore(file);
  return message.what == 'none' ? SavedSearches() : FromMessage(message);
}
void SavedSearches::Save(const std::string &file) const {
  auto message = Message();
  FromMessage(message);
  SaveMessageStore(file, message);
}
}
