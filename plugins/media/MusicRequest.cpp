// SPDX-License-Identifier: MIT
#include "PluginApi.h"
#include <string>
#include <string_view>

namespace ListiMedia {
namespace {
// Preserve UTF-8 bytes (including supplementary Unicode) in local paths.
void AppendQuoted(std::string& json, std::string_view value) {
  static const char hex[] = "0123456789abcdef";
  json += '"';
  for (unsigned char c : value) {
    if (c == '"' || c == '\\') {
      json += '\\';
      json += c;
    } else if (c < 0x20) {
      json += "\\u00";
      json += hex[c >> 4];
      json += hex[c & 15];
    } else json += c;
  }
  json += '"';
}
} // namespace
ListiResult MusicRequest(const ListiMediaBytesV1 *paths, size_t count,
                         ListiMediaBytesV1 client, ListiMediaBytesV1 user, void *context,
                         int (*emit)(void *, const char *, size_t)) {
  try {
    const auto view = [](ListiMediaBytesV1 s) { return std::string_view(s.bytes, s.size); };
    std::string json = "{\"paths\":[";
    for (size_t i = 0; i < count; ++i) {
      if (i) json += ',';
      AppendQuoted(json, view(paths[i]));
    }
    json += "],\"client\":";
    AppendQuoted(json, view(client));
    if (user.size) {
      json += ",\"user\":";
      AppendQuoted(json, view(user));
    }
    json += '}';
    return emit(context, json.data(), json.size()) ? kListiOk : kListiStopped;
  } catch (...) {
    return kListiFailed;
  }
}
} // namespace ListiMedia
