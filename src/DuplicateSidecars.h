// SPDX-License-Identifier: MIT
#pragma once
#include "DuplicateReview.h"
#include <map>

namespace Listi {
// Collected during the ordinary directory walk so each image doesn't trigger
// another scan of every sibling. Keys retain the original parent and stem.
class DuplicateSidecars {
public:
  void Observe(const std::string &path, const std::string &leaf, const struct stat &revision);
  void CompleteFolder(const std::string &path, const struct stat &revision);
  void Compare(int root, std::vector<DuplicateFile> &group, const TransferControl &) const;

private:
  struct Sidecar {
    std::string path;
    struct stat revision;
    bool ambiguous = false;
  };
  std::map<std::string, Sidecar> byStem;
  std::map<std::string, struct stat> folders;
};
}
