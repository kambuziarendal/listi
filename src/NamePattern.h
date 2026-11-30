// SPDX-License-Identifier: MIT
#pragma once
#include "NameFilter.h"
#include <algorithm>
#include <cwctype>
#include <fnmatch.h>
#include <utility>
#include <vector>

namespace Listi {
// Match shell-style selections in UTF-8 code points, independently of the
// process locale. Compile the pattern once, then reuse it for every visible row.
class NamePattern {
  struct Token {
    enum Kind { Literal, One, Star, Set } kind;
    char32_t literal = 0;
    bool negate = false;
    std::vector<std::pair<char32_t, char32_t>> ranges;
    std::vector<std::wctype_t> classes;

    explicit Token(Kind kind, char32_t value = 0) : kind(kind), literal(value) {}
    bool Accepts(char32_t value) const {
      if (kind != Set)
        return kind == One || (kind == Literal && value == literal);
      for (const auto &range : ranges)
        if (value >= range.first && value <= range.second)
          return !negate;
      for (auto type : classes)
        if (value <= 0x10ffff && std::iswctype(value, type))
          return !negate;
      return negate;
    }
  };
  std::vector<Token> tokens;
  const std::string original;
  const bool asciiPattern;
  static bool Ascii(std::string_view text) {
    return std::all_of(text.begin(), text.end(), [](unsigned char byte) { return byte < 128; });
  }

  static char32_t Literal(std::string_view &pattern) {
    if (pattern.size() > 1 && pattern.front() == '\\')
      pattern.remove_prefix(1);
    return NextNameCharacter(pattern);
  }

  // On an unclosed bracket leave the remainder untouched: '[' is literal.
  static bool ParseSet(std::string_view &tail, Token &set) {
    auto pattern = tail;
    if (!pattern.empty() && (pattern.front() == '!' || pattern.front() == '^')) {
      set.negate = true;
      pattern.remove_prefix(1);
    }
    bool first = true;
    while (!pattern.empty()) {
      if (!first && pattern.front() == ']') {
        tail = pattern.substr(1);
        return true;
      }
      first = false;
      if (pattern.substr(0, 2) == "[:") {
        const size_t end = pattern.find(":]", 2);
        if (end == std::string_view::npos)
          return false;
        const auto name = std::string(pattern.substr(2, end - 2));
        if (auto type = std::wctype(name.c_str()))
          set.classes.push_back(type);
        pattern.remove_prefix(end + 2);
        continue;
      }
      const auto low = Literal(pattern);
      auto high = low;
      if (pattern.size() >= 2 && pattern.front() == '-' && pattern[1] != ']') {
        pattern.remove_prefix(1);
        high = Literal(pattern);
      }
      set.ranges.emplace_back(low, high);
    }
    return false;
  }

public:
  explicit NamePattern(std::string_view pattern) : original(pattern), asciiPattern(Ascii(pattern)) {
    while (!pattern.empty()) {
      const char start = pattern.front();
      if (start == '*' || start == '?') {
        pattern.remove_prefix(1);
        tokens.emplace_back(start == '*' ? Token::Star : Token::One);
      } else if (start == '[') {
        pattern.remove_prefix(1);
        Token set(Token::Set);
        if (ParseSet(pattern, set))
          tokens.push_back(std::move(set));
        else
          tokens.emplace_back(Token::Literal, '[');
      } else {
        tokens.emplace_back(Token::Literal, Literal(pattern));
      }
    }
  }

  bool Matches(const std::string &entry) const {
    // Keep every native POSIX bracket/class convention for ordinary ASCII names.
    if (asciiPattern && Ascii(entry))
      return fnmatch(original.c_str(), entry.c_str(), 0) == 0;
    std::string_view name = entry;
    size_t index = 0, afterStar = std::string_view::npos;
    std::string_view retry;
    while (!name.empty()) {
      if (index < tokens.size() && tokens[index].kind == Token::Star) {
        afterStar = ++index;
        retry = name;
        continue;
      }
      if (index < tokens.size() && tokens[index].Accepts(NextNameCharacter(name))) {
        ++index;
        continue;
      }
      if (afterStar == std::string_view::npos || retry.empty())
        return false;
      NextNameCharacter(retry);
      name = retry;
      index = afterStar;
    }
    while (index < tokens.size() && tokens[index].kind == Token::Star)
      ++index;
    return index == tokens.size();
  }
};
}
