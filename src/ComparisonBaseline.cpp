// SPDX-License-Identifier: MIT
#include "ComparisonBaseline.h"
#include "ApplicationServices.h"
#include "MessageStore.h"
#include <cstdlib>
#include <fs_info.h>
#include <limits.h>
#include <stdexcept>
#include <string_view>

namespace Listi {
namespace {
constexpr uint32 Format = 'cbl1';
constexpr size_t MaxBytes = 1024 * 1024;
const char *const FileName = "Listi_compare_baseline";

bool KnownPair(const CompareEntry &entry) {
  return entry.leftHash.size() == 64 && entry.rightHash.size() == 64;
}

void Check(bool ok, const char *reason) {
  if (!ok) throw std::runtime_error(reason);
}

std::string CurrentVolume(const ComparedFolder &root) {
  struct stat st;
  fs_info volume;
  Check(root.created.tv_sec > 0 && lstat(root.canonical.c_str(), &st) == 0 && S_ISDIR(st.st_mode) &&
        st.st_dev == root.device && st.st_ino == root.node && st.st_crtim.tv_sec == root.created.tv_sec &&
        st.st_crtim.tv_nsec == root.created.tv_nsec &&
        fs_stat_dev(st.st_dev, &volume) == 0 && volume.device_name[0],
        "Cannot confirm the identity of a comparison folder.");
  return volume.device_name;
}

void AddRoot(BMessage &message, const char *key, const ComparedFolder &root) {
  BMessage value;
  Check(value.AddString("path", root.canonical.c_str()) == B_OK &&
        value.AddString("volume", CurrentVolume(root).c_str()) == B_OK && value.AddInt64("node", root.node) == B_OK &&
        value.AddInt64("birth", root.created.tv_sec) == B_OK && value.AddInt32("nanos", root.created.tv_nsec) == B_OK &&
        message.AddMessage(key, &value) == B_OK, "Cannot encode comparison roots.");
}

bool SameRoot(const BMessage &message, const char *key, const ComparedFolder &root) {
  BMessage value;
  return message.FindMessage(key, &value) == B_OK && root.canonical == value.GetString("path", "") &&
         root.node == value.GetInt64("node", -1) && root.created.tv_sec == value.GetInt64("birth", -1) &&
         root.created.tv_nsec == value.GetInt32("nanos", -1) && CurrentVolume(root) == value.GetString("volume", "");
}

enum Change { Unchanged, LeftOnly, RightOnly, Converged, Diverged, MissingLeft, MissingRight, Unknown };
constexpr const char *Labels[] = {"No content change", "Only left content changed",
  "Only right content changed", "Both changed; contents now match",
  "Conflict: both changed and contents differ", "Missing on left; right content not checked",
  "Missing on right; left content not checked", "No baseline for this file pair"};

Change Classify(const CompareEntry &entry, std::string_view prior) {
  if (entry.regularFileWithMissingPeer) {
    if (entry.state == CompareState::OnlyRight) return MissingLeft;
    if (entry.state == CompareState::OnlyLeft) return MissingRight;
  }
  if (!KnownPair(entry)) return Unknown;
  const bool left = prior.substr(0, 64) != entry.leftHash;
  const bool right = prior.substr(64) != entry.rightHash;
  if (left && right) return entry.leftHash == entry.rightHash ? Converged : Diverged;
  if (left) return LeftOnly;
  return right ? RightOnly : Unchanged;
}
}

bool BaselineEligible(const CompareResult &result) {
  return result.complete && result.checksum && !result.projectCopies && !result.HasExclusions() &&
         result.planScope == ComparePlanScope::Local &&
         (result.leftFolder.device != result.rightFolder.device ||
          result.leftFolder.node != result.rightFolder.node);
}

void SaveComparisonBaseline(const CompareResult &result) {
  Check(BaselineEligible(result), "Run a complete SHA-256 comparison of separate local folders without exclusions first.");
  const std::string path = SettingsPath(FileName).String();
  char resolved[PATH_MAX];
  Check(realpath(path.substr(0, path.rfind('/')).c_str(), resolved), "Cannot locate settings folder.");
  const std::string parent(resolved);
  for (const auto *root : {&result.leftFolder, &result.rightFolder}) {
    const auto &folder = root->canonical;
    Check(folder != "/" && parent != folder && parent.compare(0, folder.size() + 1, folder + "/") != 0,
          "Cannot save a baseline inside either compared folder.");
  }
  BMessage message(Format);
  AddRoot(message, "left", result.leftFolder);
  AddRoot(message, "right", result.rightFolder);
  // Each record is a native relative name (without NUL), NUL, two 64-byte hex digests.
  std::string bytes;
  for (const auto &entry : result.entries) {
    if (!KnownPair(entry)) continue;
    Check(bytes.size() + entry.relative.size() + 129 <= MaxBytes, "Baseline is too large; previous baseline kept.");
    bytes += entry.relative;
    bytes += '\0';
    bytes += entry.leftHash;
    bytes += entry.rightHash;
  }
  Check(!bytes.empty(), "No regular file pairs were hashed; previous baseline kept.");
  Check(message.AddData("pairs", B_RAW_TYPE, bytes.data(), bytes.size()) == B_OK, "Cannot encode comparison baseline.");
  SaveMessageStore(path, message);
}

ComparisonHistory ReviewComparisonBaseline(CompareResult &result) {
  ComparisonHistory review;
  if (!BaselineEligible(result)) return review;
  try {
    const auto saved = LoadMessageStore(SettingsPath(FileName).String(), true);
    if (saved.what == 'none' || (saved.what == Format &&
        (!SameRoot(saved, "left", result.leftFolder) || !SameRoot(saved, "right", result.rightFolder)))) {
      review.summary = "No saved baseline for this folder pair. Earlier changes are unknown.";
      return review;
    }
    const void *data;
    ssize_t size;
    Check(saved.what == Format && saved.FindData("pairs", B_RAW_TYPE, &data, &size) == B_OK && size > 0,
          "Invalid comparison baseline.");
    std::string_view bytes(static_cast<const char *>(data), size);
    std::map<std::string_view, std::string_view> pairs;
    while (!bytes.empty()) {
      const auto end = bytes.find('\0');
      Check(end != bytes.npos && end > 0 && bytes.size() - end > 128, "Incomplete comparison baseline.");
      const auto hashes = bytes.substr(end + 1, 128);
      Check(hashes.find_first_not_of("0123456789abcdef") == hashes.npos &&
            pairs.emplace(bytes.substr(0, end), hashes).second, "Invalid saved file pair.");
      bytes.remove_prefix(end + 129);
    }
    size_t counts[Unknown + 1] = {};
    std::vector<size_t> missingRows;
    review.labels.reserve(result.entries.size());
    for (const auto &entry : result.entries) {
      auto found = pairs.find(entry.relative);
      auto change = found != pairs.end() ? Classify(entry, found->second) : Unknown;
      if (change == MissingLeft || change == MissingRight)
        missingRows.push_back(review.labels.size());
      review.labels.push_back(Labels[change]);
      ++counts[change];
    }
    review.summary = "Since saved baseline: two-sided conflicts: " + std::to_string(counts[Diverged]) + "; " +
      std::to_string(counts[LeftOnly]) + " left only, " + std::to_string(counts[RightOnly]) + " right only, " +
      std::to_string(counts[Converged]) + " converged, " + std::to_string(counts[Unchanged]) + " unchanged, " +
      std::to_string(counts[Unknown]) + " without paired hashes.";
    if (!missingRows.empty())
      review.summary += " Previously paired files now missing: " +
          std::to_string(counts[MissingLeft]) + " on left, " + std::to_string(counts[MissingRight]) +
          " on right. Review these rows before restoring a file.";
    for (const auto index : missingRows) {
      auto &entry = result.entries[index];
      entry.plan = ComparePlan::Review;
      entry.copyFile.reset();
    }
  } catch (const std::exception &error) {
    review = {};
    review.summary = std::string("Comparison history unavailable: ") + error.what();
  }
  return review;
}
}
