// SPDX-License-Identifier: MIT
#pragma once
#include "FileOperation.h"
#include "VirtualFile.h"

namespace Listi {
enum class ChecksumFormat { Sha256, Sfv };
enum class ChecksumStatus { Match, Changed, Missing, Unreadable };
struct ChecksumRow {
  std::string name;
  ChecksumStatus status;
  std::string detail;
};

void CreateChecksumManifest(const std::string &manifestPath,
                            const std::vector<std::string> &selectedPaths,
                            const std::map<std::string, NodeIdentity> &expected = {},
                            const TransferControl &control = {},
                            NodeIdentity expectedFolder = {},
                            ChecksumFormat format = ChecksumFormat::Sha256);
// A malformed, incomplete or changing manifest throws; its prefix is not a result.
std::vector<ChecksumRow> VerifyChecksumManifest(const std::string &manifestPath,
                                               const TransferControl &control = {},
                                               NodeIdentity expectedManifest = {},
                                               ChecksumFormat format = ChecksumFormat::Sha256);
}
