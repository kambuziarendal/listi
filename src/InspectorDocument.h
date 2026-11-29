// SPDX-License-Identifier: MIT
#pragma once
#include "InspectorContent.h"
#include <File.h>
#include <functional>
#include <string>
#include <string_view>

namespace Inspector {
constexpr size_t kDocumentLimit = TextLimit;
// A complete local source, not a potentially truncated preview string.
class Document {
public:
  explicit Document(const std::string &path);
  Document(const Document &) = delete;
  Document &operator=(const Document &) = delete;
  const std::string &Text() const { return text; }
  size_t EncodedTextBytes(std::string_view part) const;
  size_t TextBudget() const { return kDocumentLimit - (bom ? 3 : 0); }
  // False means the user declined this save. Without an interactive caller,
  // a changed document with multiple hard links cannot be saved.
  bool Save(const std::string &text,
            const std::function<bool(nlink_t)> &confirmSharedWrite = {});

private:
  BFile source;
  std::string path, original, text;
  bool bom = false, crlf = false;
  nlink_t Guard() const;
};
}
