// SPDX-License-Identifier: MIT
#include "StoredFields.h"
#include "ShelfEntryRecord.h"
#include "ShelfCollections.h"
#include "MessageStore.h"
#include <StorageDefs.h>
#include <FindDirectory.h>
#include <Path.h>
#include <algorithm>
#include <mutex>
#include <stdexcept>
#include <sys/stat.h>

namespace Listi {
namespace {
void CheckUnchanged(const ShelfCollection *current,
                    const ShelfCollection *expected) {
  if ((!current && !expected) ||
      (current && expected &&
       std::equal(current->entries.begin(), current->entries.end(),
                  expected->entries.begin(), expected->entries.end(),
                  SameSavedShelfEntry)))
    return;
  throw std::runtime_error("The saved collection changed. Open Collections and try again.");
}

// Listi uses B_SINGLE_LAUNCH, but each Shelf window has its own looper.
std::mutex collectionEdits;
}

std::string ShelfCollections::SettingsFile() {
  BPath path;
  if (find_directory(B_USER_SETTINGS_DIRECTORY, &path) != B_OK ||
      path.Append("Lister_collections") != B_OK)
    return {};
  return path.Path();
}

const ShelfCollection *ShelfCollections::Find(const std::string &name) const {
  auto item = std::find_if(items.begin(), items.end(),
                           [&](const auto &i) { return i.name == name; });
  return item == items.end() ? nullptr : &*item;
}

std::string ShelfCollections::Name(const std::string &value) {
  const auto first = value.find_first_not_of(" \t\r\n");
  const auto last = value.find_last_not_of(" \t\r\n");
  const auto name = first == std::string::npos
                        ? std::string()
                        : value.substr(first, last - first + 1);
  if (name.empty() || name.size() > 80 ||
      std::any_of(name.begin(), name.end(),
                  [](unsigned char c) { return c < 32 || c == 127; }))
    throw std::runtime_error(
        "Use a collection name of 1 to 80 bytes without control characters.");
  return name;
}

void ShelfCollections::Put(const std::string &input, const ShelfSnapshot &shelf,
                           bool replace) {
  const auto name = Name(input);
  if (shelf.entries.empty() || shelf.entries.size() > Shelf::kMaximumEntries)
    throw std::runtime_error("Save between 1 and 1024 Shelf references.");
  std::set<std::string> paths;
  for (const auto &entry : shelf.entries) {
    const auto &path = entry.path;
    if (path.size() < 2 || path[0] != '/' || path.back() == '/' ||
        path.size() >= B_PATH_NAME_LENGTH || path.find('\0') != std::string::npos ||
        !paths.insert(path).second)
      throw std::runtime_error("Invalid or duplicate saved Shelf path.");
  }
  for (auto &item : items) {
    if (item.name != name)
      continue;
    if (!replace)
      throw std::runtime_error("That collection name is already in use.");
    item.selectedPaths = MatchShelfSelection(item.entries, item.selectedPaths, shelf.entries);
    item.entries = shelf.entries;
    return;
  }
  if (replace)
    throw std::runtime_error("That saved collection no longer exists.");
  if (items.size() >= kMaximumCollections)
    throw std::runtime_error("Saved collection limit reached (64).");
  items.push_back({name, shelf.entries, {}});
}

void ShelfCollections::Remove(const std::string &name) {
  auto item = std::find_if(items.begin(), items.end(),
                           [&](const auto &i) { return i.name == name; });
  if (item == items.end())
    throw std::runtime_error("That saved collection no longer exists.");
  items.erase(item);
}

ShelfCollections ShelfCollections::Load(const std::string &file) {
  if (file.empty())
    throw std::runtime_error("The user settings folder is unavailable.");
  const auto root = LoadMessageStore(file);
  ShelfCollections result;
  if (root.what == 'none')
    return result;
  if (root.GetInt32("version", 0) != 1)
    throw std::runtime_error("Unsupported saved Shelf collection format.");
  const auto count = StoredCount(root, "collection", kMaximumCollections);
  for (int32 i = 0; i < count; ++i) {
    const auto collection = StoredItem(root, "collection", i);
    const auto entries = StoredCount(collection, "entry", Shelf::kMaximumEntries);
    ShelfSnapshot shelf;
    std::set<std::string> selected;
    for (int32 j = 0; j < entries; ++j) {
      const auto record = StoredItem(collection, "entry", j);
      shelf.entries.push_back(DecodeShelfEntry(record));
      const auto &entry = shelf.entries.back();
      if (entry.proof && record.GetBool("selected", false))
        selected.insert(entry.path);
    }
    result.Put(collection.GetString("name", ""), shelf, false);
    result.items.back().selectedPaths = std::move(selected);
  }
  return result;
}

void ShelfCollections::Save(const std::string &file) const {
  if (file.empty())
    throw std::runtime_error("The user settings folder is unavailable.");
  BMessage root;
  CheckStoredField(root.AddInt32("version", 1));
  for (const auto &item : items) {
    BMessage collection;
    CheckStoredField(collection.AddString("name", item.name.c_str()));
    for (const auto &entry : item.entries) {
      auto encoded = EncodeShelfEntry(entry);
      if (item.selectedPaths.count(entry.path))
        CheckStoredField(encoded.AddBool("selected", true));
      CheckStoredField(collection.AddMessage("entry", &encoded));
    }
    CheckStoredField(root.AddMessage("collection", &collection));
  }
  SaveMessageStore(file, root);
}

ShelfCollections ShelfCollections::SaveCurrent(const std::string &file,
                                                const std::string &name,
                                                const ShelfSnapshot &shelf,
                                                const ShelfCollection *expected) {
  const auto canonical = Name(name);
  std::lock_guard lock(collectionEdits);
  auto latest = Load(file);
  const auto *current = latest.Find(canonical);
  if (current && !expected)
    throw std::runtime_error("That collection name is already in use.");
  CheckUnchanged(current, expected);
  latest.Put(canonical, shelf, expected != nullptr);
  latest.Save(file);
  return latest;
}

void ShelfCollections::SaveSelection(const std::string &file,
                                    const ShelfCollection &expected,
                                    const std::set<std::string> &selected) {
  std::lock_guard lock(collectionEdits);
  auto latest = Load(file);
  CheckUnchanged(latest.Find(expected.name), &expected);
  for (auto &item : latest.items) {
    if (item.name != expected.name)
      continue;
    if (item.selectedPaths != expected.selectedPaths)
      throw std::runtime_error("The saved selection changed. Reopen the collection and try again.");
    const auto verified = std::count_if(item.entries.begin(), item.entries.end(),
        [&](const auto &entry) { return entry.proof && selected.count(entry.path); });
    if (size_t(verified) != selected.size())
      throw std::runtime_error("Selection contains an unverified reference.");
    item.selectedPaths = selected;
    latest.Save(file);
    return;
  }
}

ShelfCollections ShelfCollections::DeleteSaved(const std::string &file,
                                                const ShelfCollection &expected) {
  std::lock_guard lock(collectionEdits);
  auto latest = Load(file);
  CheckUnchanged(latest.Find(expected.name), &expected);
  latest.Remove(expected.name);
  latest.Save(file);
  return latest;
}
}
