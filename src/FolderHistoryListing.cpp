// SPDX-License-Identifier: MIT
#include "StoredFields.h"
#include "DisplayPathBytes.h"
#include "FolderHistoryListing.h"
#include "FolderHistory.h"
#include "Sha256.h"
#include <cstring>
#include <stdexcept>

namespace Listi {
namespace {
constexpr size_t kDisplayLimit = 2048;
// Compare only saved metadata, never the live file or its content object.
std::string Revision(const BMessage &entry, const std::atomic_bool &cancel) {
  Sha256 revision;
  const auto seconds = entry.GetInt64("sec", 0);
  const auto fraction = entry.GetInt32("ns", 0);
  revision.Update(&seconds, sizeof(seconds));
  revision.Update(&fraction, sizeof(fraction));
  const char *content = entry.GetString("digest", entry.GetString("target", ""));
  revision.Update(content, strlen(content) + 1);
  // Filesystem attribute enumeration order is not part of the revision.
  std::map<std::string, std::string> attributes;
  const auto count = StoredCount(entry, "attr");
  for (int32 i = 0; i < count; ++i) {
    const auto attr = StoredItem(entry, "attr", i);
    if (cancel) throw std::runtime_error("Canceled.");
    Sha256 value;
    const auto type = attr.GetUInt32("type", 0);
    value.Update(&type, sizeof(type));
    const void *bytes = nullptr;
    ssize_t length = 0;
    const auto status = attr.FindData("value", B_RAW_TYPE, &bytes, &length);
    if (status == B_OK)
      value.Update(bytes, length);
    else if (status != B_NAME_NOT_FOUND)
      throw std::runtime_error("Invalid history attribute value.");
    attributes.emplace(attr.GetString("name", ""), value.Finish());
  }
  for (const auto &[name, value] : attributes) {
    revision.Update(name.c_str(), name.size() + 1);
    revision.Update(value.data(), value.size());
  }
  return revision.Finish();
}
void Collect(const BMessage &dir, const std::string &prefix, HistoryRows &rows, unsigned depth,
             bool &truncated, const std::atomic_bool &cancel) {
  const auto count = StoredCount(dir, "child");
  for (int32 i = 0; i < count; ++i) {
    const auto child = StoredItem(dir, "child", i);
    if (cancel) throw std::runtime_error("Canceled.");
    if (rows.size() >= kDisplayLimit || depth > 128) { truncated = true; return; }
    std::string name = child.GetString("name", "");
    if (name.empty() || name == "." || name == ".." || name.find('/') != std::string::npos)
      throw std::runtime_error("Invalid name in saved version.");
    auto path = prefix + name;
    mode_t mode = child.GetInt32("mode", 0);
    if (!rows.emplace(path, HistoryRow{path, Revision(child, cancel), {}, mode}).second)
      throw std::runtime_error("Duplicate path in saved version: " + DisplayPathBytes(path));
    if (S_ISDIR(mode)) Collect(child, path + "/", rows, depth + 1, truncated, cancel);
    if (truncated) return;
  }
}

}

HistoryRows DescribeVersion(const HistoryStore &history, const std::string &point, const std::string &previous,
                        std::string &status, const std::atomic_bool &cancel) {
  HistoryRows rows;
  bool truncated = false;
  const auto root = history.Browse(point);
  Collect(root, "", rows, 0, truncated, cancel);
  if (!previous.empty()) {
    HistoryRows before;
    const auto priorRoot = history.Browse(previous);
    Collect(priorRoot, "", before, 0, truncated, cancel);
    if (!truncated) {
      for (auto &[path, row] : rows) {
        auto it = before.find(path);
        if (it == before.end()) row.change = "Added";
        else {
          if (it->second.mode != row.mode || it->second.revision != row.revision)
            row.change = "Changed";
          before.erase(it);
        }
      }
      const auto mode = root.GetInt32("mode", 0);
      if (mode != priorRoot.GetInt32("mode", 0) ||
          Revision(root, cancel) != Revision(priorRoot, cancel))
        rows.emplace(".", HistoryRow{".", {}, "Changed", static_cast<mode_t>(mode)});
      for (auto &[path, row] : before) {
        row.change = "Removed";
        row.mode = 0;
        rows.emplace(path, std::move(row));
      }
    }
  }
  status = truncated ? "Listing limited; restore uses the saved version."
      : rows.empty() ? "This saved folder was empty."
      : previous.empty() ? "Read-only · Oldest saved version."
      : "Read-only · Changes since the preceding version.";
  return rows;
}
}
