// SPDX-License-Identifier: MIT
#pragma once
#include "FileOperation.h"

namespace Listi {
// Read-only SCSI INQUIRY page 83h, already checked for successful transport.
std::string ScsiBackupIdentifier(const uint8_t *page, size_t bytes);

struct DeferredFile {
  struct stat revision;
  std::string digest;
};

// Kept in this window only. Never decoded from a job message or a saved report.
class DeferredCopy {
public:
  explicit DeferredCopy(Job &);
  void CheckRegistration() const;
  void RecordSources(const std::function<bool()> &proceed);
  // No value for an unrelated mount. A matching disk with a stale folder is an error.
  std::optional<std::string> ReturningFolder(dev_t mount) const;
  void CheckSelection(const Job &, const Hooks &) const;
  bool Recorded() const { return recorded; }
  const DeferredFile &Source(const std::string &path) const { return files.at(path); }

private:
  std::map<std::string, DeferredFile> files;
  bool recorded = false;
  uint64_t volumeId = 0;
  int32_t fileDevice = -1;
  std::string hardwareId;
  off_t partitionOffset = 0;
  dev_t firstMount = -1;
  std::string relative;
  struct stat folder{};
};
Result RunDeferredCopy(const Job &, const Hooks &, const DeferredCopy &);
}
