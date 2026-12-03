// SPDX-License-Identifier: MIT
#pragma once
#include "NamePattern.h"
#include <optional>

namespace Listi {
class QuickNameFilter {
public:
  explicit QuickNameFilter(std::string_view query, bool glob = false) {
    if (glob && !query.empty())
      pattern.emplace(query);
    else
      literal = query;
  }

  bool Active() const { return pattern.has_value() || !literal.empty(); }

  bool Matches(const std::string &name, bool parent = false) const {
    if (pattern) return parent || pattern->Matches(name);
    return MatchesNameFilter(name.c_str(), literal.c_str(), parent);
  }

private:
  std::optional<NamePattern> pattern;
  std::string literal;
};
} // namespace Listi
