// SPDX-License-Identifier: MIT
#include "ArchiveSettings.h"
#include "MessageStore.h"
#include "StoredFields.h"
#include <mutex>
#include <stdexcept>
namespace Listi {
namespace {
// Listi is single-launch; its archive dialogs have separate loopers.
std::mutex archiveEdits;

void Validate(const BMessage &settings) {
  if (settings.what != 'arpf' || settings.GetInt32("version", 0) != 1)
    throw std::runtime_error(
        "Unsupported archive settings. The existing file was not changed.");
}

template<class T>
bool NeedsUpdate(const std::string &field, const T &oldValue, const T &newValue,
                 const T &current) {
  if (newValue == oldValue || newValue == current)
    return false;
  if (current != oldValue)
    throw std::runtime_error("Archive preference '" + field +
        "' changed in another dialog. Reopen this dialog to use the latest settings.");
  return true;
}
}

bool ArchiveFormatFavorite(const BMessage &settings, const std::string &format) {
  return settings.GetBool(("favorite:" + format).c_str(), format == "zip" || format == "tgz");
}

BMessage LoadArchiveSettings(const std::string &path) {
  auto settings = LoadMessageStore(path);
  if (settings.what == 'none') {
    settings.what = 'arpf';
    settings.AddInt32("version", 1);
  }
  Validate(settings);
  return settings;
}
void SaveArchiveSettings(const std::string &path, const BMessage &baseline,
                         const BMessage &draft) {
  Validate(baseline);
  Validate(draft);
  std::lock_guard<std::mutex> lock(archiveEdits);
  auto current = LoadArchiveSettings(path);
  bool changed = false;
  for (int32 i = 0; i < draft.CountNames(B_ANY_TYPE); ++i) {
    char *name = nullptr;
    type_code type;
    CheckStoredField(draft.GetInfo(B_ANY_TYPE, i, &name, &type));
    const std::string field(name);
    if (field == "default") {
      const std::string value = draft.GetString(name, "zip");
      if (!NeedsUpdate(field, std::string(baseline.GetString(name, "zip")), value,
                       std::string(current.GetString(name, "zip"))))
        continue;
      CheckStoredField(current.SetString(name, value.c_str()));
    } else if (field == "ask" || field.compare(0, 9, "favorite:") == 0) {
      auto valueOf = [&](const BMessage &message) {
        return field == "ask" ? message.GetBool(name, false)
                              : ArchiveFormatFavorite(message, field.substr(9));
      };
      if (!NeedsUpdate(field, valueOf(baseline), valueOf(draft), valueOf(current)))
        continue;
      CheckStoredField(current.SetBool(name, valueOf(draft)));
    } else if (field.compare(0, 6, "level:") == 0) {
      const int32 value = draft.GetInt32(name, 6);
      if (!NeedsUpdate(field, baseline.GetInt32(name, 6), value, current.GetInt32(name, 6)))
        continue;
      CheckStoredField(current.SetInt32(name, value));
    } else {
      continue;
    }
    changed = true;
  }
  if (changed)
    SaveMessageStore(path, current);
}
}
