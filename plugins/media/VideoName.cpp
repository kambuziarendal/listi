// SPDX-License-Identifier: MIT
#include <regex>
#include <string>

namespace ListiMedia {
namespace {
std::string Title(std::string value) {
  for (auto& ch : value) if (ch == '.' || ch == '_') ch = ' ';
  return value;
}
} // namespace
int VideoName(const char *stemText, const char *extension, void *context,
              int (*emit)(void *, const char *, const char *)) {
  try {
    static const std::regex episode(R"(^(.+?)[ ._-]+[Ss]([0-9]{2})[Ee]([0-9]{2})$)");
    static const std::regex movie(R"(^(.+?)[ ._-]+(?:\(((?:19|20)[0-9]{2})\)|((?:19|20)[0-9]{2}))$)");
    std::smatch m;
    const std::string stem(stemText);
    std::string group, leaf;
    int kind;
    if (std::regex_match(stem, m, episode)) {
      kind = 2;
      const auto series = Title(m[1]);
      group = series + " - Season " + m[2].str();
      leaf = series + " - S" + m[2].str() + "E" + m[3].str() + extension;
    } else if (std::regex_match(stem, m, movie)) {
      kind = 1;
      group = Title(m[1]) + " (" + (m[2].matched ? m[2].str() : m[3].str()) + ")";
      leaf = group + extension;
    } else return 0;
    return emit(context, group.c_str(), leaf.c_str()) ? kind : -1;
  } catch (...) {
    return -1;
  }
}
} // namespace ListiMedia
