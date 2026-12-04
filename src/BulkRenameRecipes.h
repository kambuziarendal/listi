// SPDX-License-Identifier: MIT
#pragma once
#include "BulkRename.h"

namespace Listi {
struct NamedRenameRecipe {
  std::string name;
  BulkRenameOptions rules;
};
void SaveRenameRecipe(const std::string &file, const BulkRenameOptions &);
BulkRenameOptions LoadRenameRecipe(const std::string &file);
std::map<std::string, BulkRenameOptions> LoadNamedRenameRecipes(const std::string &file);
NamedRenameRecipe SaveNamedRenameRecipe(const std::string &file, const std::string &name,
                                       const BulkRenameOptions &,
                                       const NamedRenameRecipe *expected = nullptr);
NamedRenameRecipe RenameNamedRecipe(const std::string &file,
                                    const NamedRenameRecipe &expected,
                                    const std::string &newName);
} // namespace Listi
