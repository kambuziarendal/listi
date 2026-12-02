// SPDX-License-Identifier: MIT
#pragma once
#include "FileOperation.h"
namespace Listi {
// One local entry, frozen before the name question. Duplicate uses its parent;
// Link uses the specified destination folder. No source/clipboard mutation.
Job PrepareNamedEntry(Action, const std::vector<std::string> &selection,
                      const std::string &linkDestination = "",
                      const std::map<std::string, NodeIdentity> &expected = {},
                      NodeIdentity expectedDestination = {});
// Read the frozen local rename source without following links.
struct stat InspectRenameSource(const Job &, const std::string &source);
std::string ReadRenameCaptureDate(const Job &);
std::string ReadRenameCaptureDate(const std::string &path, const struct stat &expected);
std::string SuggestNewFolderName(const std::string &folder);
void ValidateEntryLeaf(const std::string &name);
// Both the dialog and worker validate. The worker also commits exclusively.
void ValidateNewEntryName(const std::string &folder, const std::string &name);
std::string LinkText(const Job &);
}
