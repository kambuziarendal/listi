// SPDX-License-Identifier: MIT
#include "CopyReportSettings.h"

extern "C" BString __wrap__Z12SettingsPathPKc(const char *name) {
  return AuditSettingsPath(name);
}
