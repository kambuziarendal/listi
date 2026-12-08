// SPDX-License-Identifier: MIT
#include "BulkRenameInternal.h"
#include "FileProperties.h"
#include "MusicRecognitionStore.h"
#include "PlainUtf8.h"
#include <Node.h>
#include <fs_attr.h>
#include <stdexcept>
#include <string_view>

namespace Listi::BulkRenameInternal {
namespace {
const char *AttributeKey(std::string_view token) {
  if (token == "artist") return "Audio:Artist";
  if (token == "title") return "Media:Title";
  if (token == "album") return "Audio:Album";
  if (token == "track") return "Audio:Track";
  throw std::runtime_error("Unknown music field: {" + std::string(token) + "}.");
}

// Filename generation needs complete strings, never a truncated column preview.
std::string StoredField(BNode &node, const char *key, bool track) {
  if (track) {
    auto number = AttributeCell(node, key, nullptr, B_INT32_TYPE);
    return !number.empty() && number[0] >= '1' && number[0] <= '9' ? number : "";
  }
  attr_info info;
  const auto status = node.GetAttrInfo(key, &info);
  if (status == B_ENTRY_NOT_FOUND) return {};
  if (status != B_OK) throw std::runtime_error("Cannot read Tracker attribute: " + std::string(key));
  if (info.type != B_STRING_TYPE || !info.size) return {};
  if (info.size < 0 || info.size > B_FILE_NAME_LENGTH)
    throw std::runtime_error("Tracker field is too long for a filename: " + std::string(key));
  std::string text(size_t(info.size), '\0');
  if (node.ReadAttr(key, B_STRING_TYPE, 0, text.data(), text.size()) != info.size)
    throw std::runtime_error("Tracker attribute changed while reading: " + std::string(key));
  if (text.back() == '\0') text.pop_back();
  return text;
}
}

std::string MusicName(const std::string &path, const struct stat &source,
                      const std::string &pattern) {
  if (!S_ISREG(source.st_mode) || !IsMusicFilename(path))
    throw std::runtime_error("Rename from tags needs a supported local music file.");
  BNode node(path.c_str());
  struct stat observed;
  if (node.GetStat(&observed) != B_OK || Stamp(observed) != Stamp(source))
    throw std::runtime_error("The selected track changed or is unavailable.");

  const auto chosen = RecognizedMusicTags(path, source);
  std::optional<MusicTags> embedded;
  std::string stem;
  bool usedField = false;
  for (size_t i = 0; i < pattern.size();) {
    const char ch = pattern[i];
    if ((ch == '{' || ch == '}') && i + 1 < pattern.size() && pattern[i + 1] == ch) {
      stem += ch;
      i += 2;
      continue;
    }
    if (pattern[i] == '}') throw std::runtime_error("Unmatched } in music template.");
    if (pattern[i] != '{') {
      stem += pattern[i++];
      continue;
    }
    const auto end = pattern.find('}', i + 1);
    if (end == std::string::npos) throw std::runtime_error("Missing } in music template.");
    const auto token = std::string_view(pattern).substr(i + 1, end - i - 1);
    const auto *key = AttributeKey(token);
    std::string value = MusicValue(chosen, key);
    if (value.empty()) value = StoredField(node, key, token == "track");
    if (value.empty()) {
      if (!embedded) embedded = ReadMusicTags(path, source);
      value = MusicValue(*embedded, key);
    }
    if (value.empty()) throw std::runtime_error("Missing music field: {" + std::string(token) + "}.");
    stem += value;
    usedField = true;
    i = end + 1;
  }
  if (!usedField) throw std::runtime_error("Include at least one music field in the template.");
  if (!ValidPlainUtf8(stem) || stem.find_first_of("\r\n\t") != std::string::npos)
    throw std::runtime_error("Music template produced invalid text or a control character.");
  // The existing batch name validator checks occupied, duplicate and illegal leaves.
  return stem + path.substr(path.rfind('.'));
}
} // namespace Listi::BulkRenameInternal
