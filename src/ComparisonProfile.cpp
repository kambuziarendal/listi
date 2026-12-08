// SPDX-License-Identifier: MIT
#include "ComparisonProfile.h"
#include "MessageStore.h"
#include "StoredFields.h"
#include <mutex>

namespace Listi {
namespace {
constexpr uint32 kFormat = 'cmp1';
std::mutex profileLock;

CompareCriteria Decode(const BMessage &stored) {
  CompareCriteria criteria;
  const char *fileGlob, *directoryGlob;
  int32 seconds;
  if (stored.what != kFormat ||
      stored.FindBool("checksum", &criteria.checksum) != B_OK ||
      stored.FindString("fileGlob", &fileGlob) != B_OK ||
      stored.FindString("directoryGlob", &directoryGlob) != B_OK ||
      stored.FindBool("permissions", &criteria.comparePermissions) != B_OK ||
      stored.FindInt32("modificationTimes", &seconds) != B_OK)
    throw std::runtime_error("Invalid comparison profile.");
  criteria.ignoreGlob = fileGlob;
  criteria.ignoreDirectoryGlob = directoryGlob;
  criteria.modificationTimes = static_cast<ModificationTimeCheck>(seconds);
  criteria.Validate();
  return criteria;
}
}

CompareCriteria LoadComparisonProfile(const std::string &file) {
  const auto stored = LoadMessageStore(file, true);
  if (stored.what == 'none')
    throw std::runtime_error("No saved comparison profile.");
  return Decode(stored);
}

void SaveComparisonProfile(const std::string &file, const CompareCriteria &criteria) {
  criteria.Validate();
  BMessage stored(kFormat);
  CheckStoredField(stored.AddBool("checksum", criteria.checksum));
  CheckStoredField(stored.AddString("fileGlob", criteria.ignoreGlob.c_str()));
  CheckStoredField(stored.AddString("directoryGlob", criteria.ignoreDirectoryGlob.c_str()));
  CheckStoredField(stored.AddBool("permissions", criteria.comparePermissions));
  CheckStoredField(stored.AddInt32("modificationTimes", static_cast<int32>(criteria.modificationTimes)));

  std::lock_guard<std::mutex> lock(profileLock);
  const auto previous = LoadMessageStore(file, true);
  if (previous.what != 'none')
    Decode(previous); // Do not replace an unreadable or unsupported profile.
  SaveMessageStore(file, stored);
}
}
