// SPDX-License-Identifier: MIT
#pragma once
#include "NamePattern.h"
#include <memory>
#include <optional>
#include <regex.h>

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
      CompileRegex();
  }

  const std::string &Query() const { return query; }
  NameFilterMode Mode() const { return mode; }
  const std::string &Error() const { return error; }
  bool Active() const { return !query.empty(); }

  bool Matches(const std::string &name, bool parent = false) const {
    if (parent) return true;
    if (!error.empty()) return false;
    if (pattern) return pattern->Matches(name);
    if (expression) return regexec(expression.get(), name.c_str(), 0, nullptr, 0) == 0;
    return MatchesNameFilter(name.c_str(), query.c_str());
  }

private:
  struct FreeRegex {
    void operator()(regex_t *compiled) const {
      regfree(compiled);
      delete compiled;
    }
  };

  void CompileRegex() {
    if (query.size() > 128) {
      error = "Use at most 128 bytes.";
      return;
    }
    // The native engine may expand counted repeats or backtrack on
    // backreferences. Do not allow those in a live filter on the UI thread.
    for (size_t i = 0; i < query.size(); ++i) {
      if (query[i] == '{' || query[i] == '}') {
        error = "Counted repeats are not supported. Escape literal braces.";
        return;
      }
      if (query[i] == '\\' && i + 1 < query.size()) {
        const auto escaped = query[++i];
        if (escaped >= '1' && escaped <= '9') {
          error = "Backreferences are not supported.";
          return;
        }
      }
    }
    auto compiled = std::make_unique<regex_t>();
    const int result = regcomp(compiled.get(), query.c_str(), REG_EXTENDED | REG_NOSUB);
    if (result != 0) {
      char detail[160];
      regerror(result, compiled.get(), detail, sizeof(detail));
      error = detail;
      return;
    }
    expression.reset(compiled.release());
  }

  std::string query, error;
  NameFilterMode mode;
  std::optional<NamePattern> pattern;
  std::unique_ptr<regex_t, FreeRegex> expression;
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
