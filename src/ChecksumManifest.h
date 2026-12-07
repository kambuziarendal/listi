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

struct ReceiptResult {
  size_t saved = 0, omitted = 0;
  std::vector<ChecksumRow> examples;
};
ReceiptResult SaveCopyReceipt(const std::string &manifest, const JobReportStore &report,
                              const TransferControl &, NodeIdentity expectedFolder = {});

// Read through the pinned root and reject a different revision from the listing.
std::string VerifiedFileSha256(int root, const std::string &prefix, const std::string &relative,
                               const struct stat &listed, const TransferControl &);
void CreateChecksumManifest(const std::string &manifestPath,
                            const std::vector<std::string> &selectedPaths,
                            const std::map<std::string, NodeIdentity> &expected = {},
                            const TransferControl &control = {},
                            NodeIdentity expectedFolder = {},
                            ChecksumFormat format = ChecksumFormat::Sha256);
// Counts distinct requested SHA-256 digests, not file paths or independent copies.
struct ContentCoverage {
  size_t found = 0, requested = 0;
};

// A malformed, incomplete or changing manifest throws; its prefix is not a result.
std::vector<ChecksumRow> VerifyChecksumManifest(const std::string &manifestPath,
                                               const TransferControl &control = {},
                                               NodeIdentity expectedManifest = {},
                                               ChecksumFormat format = ChecksumFormat::Sha256,
                                               ContentCoverage *coverage = nullptr);
}
