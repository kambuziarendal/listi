// SPDX-License-Identifier: MIT
#include "PortableShelf.h"
#include "ExclusiveFileOutput.h"
#include "ManifestFiles.h"
#include "MessageStore.h"
#include "ShelfEntryRecord.h"
#include "StoredFields.h"
#include <cstring>

namespace Listi {
namespace {
constexpr uint32 kPortableShelf = 'pshf';

std::string RelativeName(const BMessage &record) {
  const void *data;
  ssize_t length;
  if (record.FindData("path", B_STRING_TYPE, &data, &length) != B_OK ||
      length < 2 || length > B_PATH_NAME_LENGTH ||
      strnlen(static_cast<const char *>(data), length) != size_t(length - 1))
    throw std::runtime_error("Invalid portable collection path.");
  std::string name(static_cast<const char *>(data), length - 1);
  ManifestFiles::ValidateRelative(name);
  return name;
}
}

void ExportPortableShelf(const std::string &file, const ShelfSnapshot &snapshot) {
  ManifestFiles::Destination dest(file);
  if (snapshot.entries.empty() || snapshot.entries.size() > Shelf::kMaximumEntries)
    throw std::runtime_error("Export between 1 and 1024 Shelf references.");
  BMessage document(kPortableShelf);
  CheckStoredField(document.AddInt32("version", 1));
  for (const auto &entry : snapshot.entries) {
    if (entry.path.compare(0, dest.prefix.size(), dest.prefix) != 0)
      throw std::runtime_error("Save the collection in a common parent of all references.");
    if (!entry.proof || entry.State() != ShelfState::Ready ||
        dev_t(entry.identity.device) != dest.folder.st_dev)
      throw std::runtime_error("A portable collection needs verified references on the same BFS volume: " + entry.path);
    auto relative = entry;
    relative.path = entry.path.substr(dest.prefix.size());
    ManifestFiles::ValidateRelative(relative.path);
    auto encoded = EncodeShelfEntry(relative);
    CheckStoredField(document.AddMessage("entry", &encoded));
  }
  const auto size = document.FlattenedSize();
  if (size <= 0 || size > 1024 * 1024)
    throw std::runtime_error("The portable collection is too large.");
  std::vector<char> bytes(size);
  CheckStoredField(document.Flatten(bytes.data(), size));
  SaveExclusiveFile(dest.directory.Descriptor(), dest.leaf, 0600, [&](int fd) {
    WriteOutputBytes(fd, bytes.data(), bytes.size());
  }, [&] { dest.directory.Verify(); });
}

void ImportPortableShelf(const std::string &file, Shelf &working, size_t expectedRevision) {
  ManifestFiles::Destination project(file);
  const auto document = LoadMessageStore(file, true);
  if (document.what != kPortableShelf || document.GetInt32("version", 0) != 1)
    throw std::runtime_error("Not a supported portable Shelf collection.");
  const int32 count = StoredCount(document, "entry", Shelf::kMaximumEntries);
  if (!count)
    throw std::runtime_error("The portable collection is empty.");
  std::vector<ShelfEntry> expected;
  std::vector<std::string> paths;
  for (int32 i = 0; i < count; ++i) {
    const auto record = StoredItem(document, "entry", i);
    const auto relative = RelativeName(record);
    auto entry = DecodeShelfEntry(record);
    entry.path = project.prefix + relative;
    if (!entry.proof)
      throw std::runtime_error("Missing file identity for " + relative);
    paths.push_back(entry.path);
    expected.push_back(std::move(entry));
  }
  // Capture only the literal rebased paths. Do not use the saved-reference
  // volume search: a relative reference cannot be satisfied outside the project.
  Shelf checked;
  if (checked.Add(paths) != expected.size())
    throw std::runtime_error("Duplicate or aliased references in portable collection.");
  auto snapshot = checked.Snapshot();
  for (size_t i = 0; i < expected.size(); ++i) {
    const auto &entry = snapshot.entries[i];
    // Capture canonicalizes parents, not leaves. An intervening symlink that
    // redirects the path therefore cannot pass this path-and-proof comparison.
    if (!SameSavedShelfEntry(expected[i], entry) ||
        dev_t(entry.identity.device) != project.folder.st_dev)
      throw std::runtime_error("Portable reference no longer matches its original: " + expected[i].path);
  }
  project.directory.Verify();
  working.Load(std::move(snapshot.entries), expectedRevision);
}
}
