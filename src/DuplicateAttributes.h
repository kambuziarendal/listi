// SPDX-License-Identifier: MIT
#pragma once
#include "DuplicateReview.h"
#include <map>

namespace Listi {
struct DuplicateAttribute {
  uint32_t type;
  off_t size;
  std::string digest;
};
using DuplicateAttributes = std::map<std::string, DuplicateAttribute>;

DuplicateAttributes ReadDuplicateAttributes(int root, const DuplicateFile &, const TransferControl &);
std::string CompareDuplicateAttributes(const DuplicateAttributes &reference, const DuplicateAttributes &other);
}
