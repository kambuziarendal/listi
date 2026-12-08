// SPDX-License-Identifier: MIT
#pragma once
#include <memory>
#include <regex.h>
#include <string>
#include <string_view>

namespace Listi {
class BoundedNameRegex {
public:
  explicit BoundedNameRegex(const std::string &query, int flags = 0) {
    error = CheckPattern(query);
    if (!error.empty())
      return;

    auto compiled = std::make_unique<regex_t>();
    const int result = regcomp(compiled.get(), query.c_str(), REG_EXTENDED | flags);
    if (result != 0) {
      char detail[160];
      regerror(result, compiled.get(), detail, sizeof(detail));
      error = detail;
      return;
    }
    expression.reset(compiled.release());
  }

  const std::string &Error() const { return error; }
  const regex_t *Get() const { return expression.get(); }

private:
  static std::string CheckPattern(std::string_view query) {
    constexpr size_t maxPatternBytes = 128;
    if (query.size() > maxPatternBytes)
      return "Pattern is " + std::to_string(query.size()) + " bytes; maximum is " +
             std::to_string(maxPatternBytes) + " bytes.";
    // Counted repeats can expand during compilation. Backreferences can
    // force the native matcher to backtrack on the UI thread.
    for (size_t i = 0; i < query.size(); ++i) {
      if (query[i] == '{' || query[i] == '}')
        return "Counted repeats are not supported. Escape literal braces.";
      if (query[i] == '\\' && i + 1 < query.size()) {
        const auto escaped = query[++i];
        if (escaped >= '1' && escaped <= '9')
          return "Backreferences in the pattern are not supported.";
      }
    }
    return {};
  }

  struct FreeRegex {
    void operator()(regex_t *compiled) const {
      regfree(compiled);
      delete compiled;
    }
  };

  std::string error;
  std::unique_ptr<regex_t, FreeRegex> expression;
};
} // namespace Listi
