// SPDX-License-Identifier: MIT
#pragma once
#include "FileOperation.h"
#include "VirtualFile.h"

namespace Listi {
size_t SplitFile(const std::string &sourcePath, const std::string &setFolder, uint64_t partSize,
                 NodeIdentity expectedSource = {}, const TransferControl &control = {},
                 NodeIdentity expectedParent = {});
void CombineFileParts(const std::string &manifestPath, const std::string &outputPath,
                      NodeIdentity expectedManifest = {}, const TransferControl &control = {},
                      NodeIdentity expectedParent = {});
}
