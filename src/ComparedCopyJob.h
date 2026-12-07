// SPDX-License-Identifier: MIT
#pragma once
#include "FileOperation.h"

namespace Listi {
// Single local regular file, copied to an unused name. The synchronous
// worker checks this revision in addition to its ordinary publication guards.
struct TransferControl;
struct CompareResult;
bool CanUpdateComparedFile(const CompareResult &, size_t);
Result UpdateComparedFile(const CompareResult &, size_t, const TransferControl &);
// The staged file is private, flushed, and verified against the plan digest.
using DownloadPublisher = std::function<Result(const std::string &, const struct stat &)>;
Result RunComparedDownload(const Job &, const Hooks &, const FileEntry &,
                              const std::string &digest, const TransferControl &, const DownloadPublisher &);
// Only the in-process, explicitly confirmed per-pair update supplies these hashes.
struct ComparedReplacement {
  const struct stat &target;
  const std::string &sourceDigest, &targetDigest;
};
Result RunComparedReplacement(const Job &, const Hooks &, const struct stat &source,
                              const ComparedReplacement &);
Result RunComparedCopy(const Job &, const Hooks &, const struct stat &revision);
Result RunComparedSyncCopy(const Job &, const Hooks &, const struct stat &revision,
                           const std::string &digest);
}
