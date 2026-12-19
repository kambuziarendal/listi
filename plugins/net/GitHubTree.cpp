// SPDX-License-Identifier: MIT
#include "PluginApi.h"
#include <Json.h>
#include <JsonMessageWriter.h>
#include <cmath>
#include <cstdio>
#include <set>
#include <stdexcept>
#include <string_view>

namespace ListiNet {
namespace {
bool ObjectId(const std::string &id) {
  return id.size() == 40 && id.find_first_not_of("0123456789abcdef") == std::string::npos;
}
[[noreturn]] void InvalidTree() {
  throw std::runtime_error("GitHub returned an invalid or incomplete directory listing.");
}
}
ListiResult GitHubTree(const char *json, size_t size, const char *requested,
                       const ListiGitHubHostV1 *host, char *resolved, size_t resolvedSize,
                       char *error, size_t errorSize) {
  try {
    BMessage result, entries;
    bool truncated;
    if (BJson::Parse(json, size, result) != B_OK ||
        result.FindBool("truncated", &truncated) != B_OK ||
        result.FindMessage("tree", &entries) != B_OK || entries.what != B_JSON_MESSAGE_WHAT_ARRAY)
      InvalidTree();
    if (truncated)
      throw std::runtime_error("GitHub truncated this directory listing; reload a smaller folder.");
    const std::string treeId = result.GetString("sha", "");
    if (!ObjectId(treeId) || (std::string_view(requested) != "HEAD" && treeId != requested))
      InvalidTree();
    std::set<std::string> names;
    const int32 count = entries.CountNames(B_ANY_TYPE);
    for (int32 i = 0; i < count; ++i) {
      if (!host->proceed(host->context)) return kListiStopped;
      BMessage row;
      if (entries.FindMessage(std::to_string(i).c_str(), &row) != B_OK)
        InvalidTree();
      const std::string name = row.GetString("path", ""), id = row.GetString("sha", "");
      ListiGitHubRowV1 file{name.c_str(), id.c_str(), 0, 0, 0, 0, 1, 1};
      if (!ObjectId(id) || !names.insert(name).second ||
          name.find_first_of("\r\n") != std::string::npos)
        InvalidTree();
      const std::string mode = row.GetString("mode", ""), type = row.GetString("type", "");
      if (type == "tree" && mode == "040000") {
        file.directory = true;
        file.permissions = 0755;
        file.sizeKnown = false;
      } else if (type == "blob" && (mode == "100644" || mode == "100755")) {
        const double bytes = row.GetDouble("size", -1);
        if (!(bytes >= 0 && bytes <= 9007199254740991.0 && std::floor(bytes) == bytes))
          InvalidTree();
        file.size = static_cast<int64_t>(bytes);
        file.permissions = mode == "100755" ? 0755 : 0644;
      } else if ((type == "blob" && mode == "120000") || (type == "commit" && mode == "160000")) {
        file.link = true; // Never follow Git symlinks or submodules.
        file.sizeKnown = file.permissionsKnown = false;
      } else
        InvalidTree();
      if (!host->row(host->context, &file)) return kListiStopped;
    }
    if (resolvedSize <= treeId.size()) InvalidTree();
    snprintf(resolved, resolvedSize, "%s", treeId.c_str());
    return kListiOk;
  } catch (const std::exception &failure) {
    snprintf(error, errorSize, "%s", failure.what());
  } catch (...) {
    snprintf(error, errorSize, "%s", "GitHub directory parsing failed.");
  }
  return kListiFailed;
}
} // namespace ListiNet
