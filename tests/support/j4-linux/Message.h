// SPDX-License-Identifier: MIT
#pragma once
// Fixture-only scalar encoder. The production MessageStore owns the actual
// filesystem protocol; native BMessage binary encoding is not under test.
#include "DataIO.h"
#include <cstdint>
#include <cstring>
#include <iomanip>
#include <map>
#include <sstream>
#include <string>

using int32 = int32_t;
using int64 = int64_t;
using uint32 = uint32_t;
using status_t = int;
constexpr status_t B_OK = 0;

class BMessage {
public:
  explicit BMessage(uint32 kind = 0) : what(kind) {}
  uint32 what;
  status_t SetString(const char *key, const char *value) { strings[key] = value; return B_OK; }
  status_t AddString(const char *key, const char *value) { return SetString(key, value); }
  status_t SetInt64(const char *key, int64 value) { integers[key] = value; return B_OK; }
  status_t AddInt64(const char *key, int64 value) { return SetInt64(key, value); }
  status_t SetInt32(const char *key, int32 value) { return SetInt64(key, value); }
  status_t AddInt32(const char *key, int32 value) { return SetInt32(key, value); }
  bool HasString(const char *key) const { return strings.count(key); }
  bool HasInt64(const char *key) const { return integers.count(key); }
  const char *GetString(const char *key, const char *fallback) const {
    auto found = strings.find(key);
    return found == strings.end() ? fallback : found->second.c_str();
  }
  int64 GetInt64(const char *key, int64 fallback) const {
    auto found = integers.find(key);
    return found == integers.end() ? fallback : found->second;
  }
  int32 GetInt32(const char *key, int32 fallback) const { return GetInt64(key, fallback); }
  size_t FlattenedSize() const { return FlattenString().size(); }
  status_t Flatten(char *bytes, size_t size) const {
    const auto body = FlattenString();
    if (body.size() != size) return -1;
    std::memcpy(bytes, body.data(), size);
    return B_OK;
  }
  status_t Unflatten(const BMemoryIO *bytes) {
    std::istringstream input(std::string(static_cast<const char *>(bytes->data), bytes->size));
    size_t n, m;
    if (!(input >> what >> n >> m) || n + m > 64) return -1;
    for (size_t i = 0; i < n; ++i) {
      std::string key, value;
      if (!(input >> std::quoted(key) >> std::quoted(value))) return -1;
      strings.emplace(key, value);
    }
    for (size_t i = 0; i < m; ++i) {
      std::string key;
      int64 value;
      if (!(input >> std::quoted(key) >> value)) return -1;
      integers.emplace(key, value);
    }
    return B_OK;
  }

private:
  std::map<std::string, std::string> strings;
  std::map<std::string, int64> integers;
  std::string FlattenString() const {
    std::ostringstream out;
    out << what << ' ' << strings.size() << ' ' << integers.size() << '\n';
    for (const auto &[key, value] : strings) out << std::quoted(key) << ' ' << std::quoted(value) << '\n';
    for (const auto &[key, value] : integers) out << std::quoted(key) << ' ' << value << '\n';
    return out.str();
  }
};
