// SPDX-License-Identifier: MIT
#pragma once
#include "BoundedNameRegex.h"
#include "NamePattern.h"
#include <optional>

namespace Listi {
class QuickNameFilter {
public:
  explicit QuickNameFilter(std::string_view query, bool glob = false)
      : QuickNameFilter(query, glob ? NameFilterMode::Glob : NameFilterMode::Literal) {}

  QuickNameFilter(std::string_view text, NameFilterMode mode) : query(text), mode(mode) {
    if (query.empty()) return;
    if (mode == NameFilterMode::Glob)
      pattern.emplace(query);
    else if (mode == NameFilterMode::Regex)
      expression.emplace(query, REG_NOSUB);
  }

  const std::string &Query() const { return query; }
  NameFilterMode Mode() const { return mode; }
  const std::string &Error() const { return expression ? expression->Error() : error; }
  bool Active() const { return !query.empty(); }

  bool Matches(const std::string &name, bool parent = false) const {
    if (parent) return true;
    if (!Error().empty()) return false;
    if (pattern) return pattern->Matches(name);
    if (expression) return regexec(expression->Get(), name.c_str(), 0, nullptr, 0) == 0;
    return MatchesNameFilter(name.c_str(), query.c_str());
  }

private:
  std::string query, error;
  NameFilterMode mode;
  std::optional<NamePattern> pattern;
  std::optional<BoundedNameRegex> expression;
};

// Keep a compiled valid criterion independently of an unfinished edit.
class QuickNameFilterState {
public:
  bool Update(std::string_view query, NameFilterMode mode) {
    if (applied->Query() != query || applied->Mode() != mode) {
      auto draft = std::make_unique<QuickNameFilter>(query, mode);
      if (!draft->Error().empty()) {
        error = "Regex not applied: " + draft->Error() + "\nPrevious filter and selection kept.";
        return false;
      }
      applied = std::move(draft);
    }
    error.clear();
    return true;
  }

  const QuickNameFilter &Applied() const { return *applied; }
  const std::string &Error() const { return error; }

private:
  std::unique_ptr<QuickNameFilter> applied = std::make_unique<QuickNameFilter>("");
  std::string error;
};
} // namespace Listi
