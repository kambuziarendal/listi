// SPDX-License-Identifier: MIT
#pragma once
#include "FileOperation.h"

namespace Listi {
// Single local regular file, copied to an unused name. The synchronous
// worker checks this revision in addition to its ordinary publication guards.
struct TransferControl;
// The staged file is private, flushed, and verified against the plan digest.
using DownloadPublisher = std::function<Result(const std::string &, const struct stat &)>;
Result RunComparedDownload(const Job &, const Hooks &, const FileEntry &,
                              const std::string &digest, const TransferControl &, const DownloadPublisher &);
Result RunComparedCopy(const Job &, const Hooks &, const struct stat &revision);
}
