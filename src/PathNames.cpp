// SPDX-License-Identifier: MIT
// Pure path rules, compiled into both Listi and its add-ons.
#include "ArchiveBackend.h"
#include <cstring>

namespace Listi {
std::string Join(const std::string &a, const std::string &b) {
  return a + (a.empty() || a.back() == '/' ? "" : "/") + b;
}
std::string Leaf(const std::string &p) {
  auto n = p.find_last_of('/');
  return n == std::string::npos ? p : p.substr(n + 1);
}

bool HasArchiveDrivePrefix(std::string_view name) {
  return name.size() > 1 && name[1] == ':' &&
         ((name[0] >= 'A' && name[0] <= 'Z') ||
          (name[0] >= 'a' && name[0] <= 'z'));
}

std::string SafeArchivePath(const char *raw) {
  if (!raw)
    throw std::runtime_error("Archive entry has no name");
  const size_t length = strnlen(raw, 32769);
  if (length > 32768)
    throw std::runtime_error("Archive path is too long");
  const std::string_view name(raw, length);
  if (!name.empty() && (name[0] == '/' || name[0] == '\\'))
    throw std::runtime_error("Archive contains an unsafe absolute path");
  if (name.find('\\') != std::string::npos ||
      name.find_first_of("\r\n") != std::string::npos)
    throw std::runtime_error("Archive contains an unsupported path");
  std::string out;
  size_t at = 0;
  while (at < name.size()) {
    auto end = name.find('/', at);
    if (end == std::string::npos)
      end = name.size();
    auto part = name.substr(at, end - at);
    if (part == ".." || (out.empty() && HasArchiveDrivePrefix(part)))
      throw std::runtime_error(
          "Archive contains an unsafe parent or drive path");
    if (!part.empty() && part != ".") {
      if (!out.empty())
        out += '/';
      out += part;
    }
    at = end + 1;
  }
  return out;
}
} // namespace Listi
