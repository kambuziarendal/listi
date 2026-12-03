// SPDX-License-Identifier: MIT
#pragma once
#include "VirtualFile.h"

namespace Listi {
void GetGitHubObject(const Location &, const std::string &object, bool raw,
                     const DataSink &, const TransferControl &);
std::vector<FileEntry> ListGitHub(const Location &, const TransferControl &);
std::vector<FileEntry> ListGitHubTree(const FileEntry &, const TransferControl &);
bool StatGitHub(const Location &, FileEntry &, const TransferControl &);
void ReadGitHub(const Location &, const DataSink &, const TransferControl &);
}
