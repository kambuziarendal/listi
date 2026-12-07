// SPDX-License-Identifier: MIT
#include "ComparisonBaseline.h"
#include "ApplicationServices.h"
#include "MessageStore.h"
#include "Sha256.h"
#include <algorithm>
#include <cstdlib>
#include <fs_info.h>
#include <limits.h>
#include <optional>
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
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

std::string PairBaselinePath(const CompareResult &result, const std::string &leftVolume,
                             const std::string &rightVolume) {
  Sha256 hash;
  const auto addRoot = [&](const ComparedFolder &root, const std::string &volume) {
    // Native paths and volume names contain no NUL. Terminate each field so
    // neither separators in names nor varying field lengths can alias a key.
    for (const auto &field : {root.canonical, volume, std::to_string(root.node),
                              std::to_string(root.created.tv_sec), std::to_string(root.created.tv_nsec)})
      hash.Update(field.c_str(), field.size() + 1);
  };
  if (result.leftFolder.canonical < result.rightFolder.canonical) {
    addRoot(result.leftFolder, leftVolume);
    addRoot(result.rightFolder, rightVolume);
  } else {
    addRoot(result.rightFolder, rightVolume);
    addRoot(result.leftFolder, leftVolume);
  }
  const auto leaf = std::string(FileName) + "_" + hash.Finish();
  return SettingsPath(leaf.c_str()).String();
}

void AddRoot(BMessage &message, const char *key, const ComparedFolder &root, const std::string &volume) {
  BMessage value;
  Check(value.AddString("path", root.canonical.c_str()) == B_OK &&
        value.AddString("volume", volume.c_str()) == B_OK && value.AddInt64("node", root.node) == B_OK &&
        value.AddInt64("birth", root.created.tv_sec) == B_OK && value.AddInt32("nanos", root.created.tv_nsec) == B_OK &&
        message.AddMessage(key, &value) == B_OK, "Cannot encode comparison roots.");
}

bool SameRoot(const BMessage &message, const char *key, const ComparedFolder &root, const std::string &volume) {
  BMessage value;
  return message.FindMessage(key, &value) == B_OK && root.canonical == value.GetString("path", "") &&
         root.node == value.GetInt64("node", -1) && root.created.tv_sec == value.GetInt64("birth", -1) &&
         root.created.tv_nsec == value.GetInt32("nanos", -1) && volume == value.GetString("volume", "");
}

enum Change { Unchanged, LeftOnly, RightOnly, Converged, Diverged,
  MissingLeft, MissingLeftChanged, MissingLeftUnchanged,
  MissingRight, MissingRightChanged, MissingRightUnchanged, Unknown };
constexpr const char *Labels[] = {"No content change", "Only left content changed",
  "Only right content changed", "Both changed; contents now match",
  "Conflict: both changed and contents differ",
  "Missing on left; right content unknown", "Missing on left; right content changed",
  "Missing on left; right content unchanged",
  "Missing on right; left content unknown", "Missing on right; left content changed",
  "Missing on right; left content unchanged", "No baseline for this file pair"};

Change Classify(const CompareEntry &entry, std::string_view priorLeft, std::string_view priorRight) {
  if (entry.regularFileWithMissingPeer) {
    if (entry.state == CompareState::OnlyRight) {
      if (entry.rightHash.empty()) return MissingLeft;
      return entry.rightHash == priorRight ? MissingLeftUnchanged : MissingLeftChanged;
    }
    if (entry.state == CompareState::OnlyLeft) {
      if (entry.leftHash.empty()) return MissingRight;
      return entry.leftHash == priorLeft ? MissingRightUnchanged : MissingRightChanged;
    }
  }
  if (!KnownPair(entry)) return Unknown;
  const bool left = priorLeft != entry.leftHash;
  const bool right = priorRight != entry.rightHash;
  if (left && right) return entry.leftHash == entry.rightHash ? Converged : Diverged;
  if (left) return LeftOnly;
  return right ? RightOnly : Unchanged;
}

bool BaselineScope(const CompareResult &result) {
  return result.checksum && !result.projectCopies && !result.HasExclusions() &&
         result.planScope == ComparePlanScope::Local &&
         (result.leftFolder.device != result.rightFolder.device ||
          result.leftFolder.node != result.rightFolder.node);
}
}

bool BaselineEligible(const CompareResult &result) {
  return result.complete && BaselineScope(result);
}

namespace {
class PairWriter {
  int fd = -1;
public:
  explicit PairWriter(const std::string &path) {
    const auto slash = path.rfind('/');
    const auto lockPath = path.substr(0, slash + 1) + "." + path.substr(slash + 1) + ".lock";
    fd = open(lockPath.c_str(), O_CREAT | O_RDWR | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK, 0600);
    struct stat st;
    if (fd < 0 || fstat(fd, &st) || !S_ISREG(st.st_mode) || st.st_uid != geteuid() ||
        st.st_nlink != 1 || (st.st_mode & 0077) || flock(fd, LOCK_EX | LOCK_NB)) {
      if (fd >= 0) close(fd);
      throw std::runtime_error("Cannot lock this folder pair. Check for another baseline writer and compare again.");
    }
  }
  ~PairWriter() { close(fd); }
  PairWriter(const PairWriter &) = delete;
  PairWriter &operator=(const PairWriter &) = delete;
};

std::string CheckedSavePath(const CompareResult &result) {
  Check(BaselineEligible(result), "Run a complete SHA-256 comparison of separate local folders without exclusions first.");
  const auto leftVolume = CurrentVolume(result.leftFolder), rightVolume = CurrentVolume(result.rightFolder);
  const auto path = PairBaselinePath(result, leftVolume, rightVolume);
  char resolved[PATH_MAX];
  Check(realpath(path.substr(0, path.rfind('/')).c_str(), resolved), "Cannot locate settings folder.");
  const std::string parent(resolved);
  for (const auto *root : {&result.leftFolder, &result.rightFolder}) {
    const auto &folder = root->canonical;
    Check(folder != "/" && parent != folder && parent.compare(0, folder.size() + 1, folder + "/") != 0,
          "Cannot save a baseline inside either compared folder.");
  }
  return path;
}

BMessage ReadPair(const std::string &path, std::string &version) {
  auto bytes = ReadMessageStoreBytes(path, true);
  if (bytes.empty())
    bytes = ReadMessageStoreBytes(SettingsPath(FileName).String(), true);
  Sha256 digest;
  if (!bytes.empty()) digest.Update(bytes.data(), bytes.size());
  version = digest.Finish();
  return DecodeMessageStore(bytes);
}
}

std::string SaveComparisonBaseline(const CompareResult &result, std::string_view expectedVersion) {
  const auto path = CheckedSavePath(result);
  PairWriter writer(path);
  if (!expectedVersion.empty()) {
    std::string current;
    ReadPair(path, current);
    Check(current == expectedVersion, "This baseline changed since comparison. Compare again before saving.");
  }
  const auto leftVolume = CurrentVolume(result.leftFolder), rightVolume = CurrentVolume(result.rightFolder);
  BMessage message(Format);
  AddRoot(message, "left", result.leftFolder, leftVolume);
  AddRoot(message, "right", result.rightFolder, rightVolume);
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
  std::string version;
  ReadPair(path, version);
  return version;
}

namespace {
struct SavedBaseline {
  std::string status;
  std::map<std::string, std::string, std::less<>> pairs;
  bool reversed = false;
  std::string version;
  BMessage message;
};

SavedBaseline LoadBaseline(const CompareResult &result) {
  SavedBaseline baseline;
  try {
    const auto leftVolume = CurrentVolume(result.leftFolder), rightVolume = CurrentVolume(result.rightFolder);
    auto &saved = baseline.message;
    saved = ReadPair(PairBaselinePath(result, leftVolume, rightVolume), baseline.version);
    Check(saved.what == 'none' || saved.what == Format, "Invalid comparison baseline.");
    const bool sameOrder = saved.what == Format &&
        SameRoot(saved, "left", result.leftFolder, leftVolume) &&
        SameRoot(saved, "right", result.rightFolder, rightVolume);
    baseline.reversed = !sameOrder && saved.what == Format &&
        SameRoot(saved, "right", result.leftFolder, leftVolume) &&
        SameRoot(saved, "left", result.rightFolder, rightVolume);
    if (!sameOrder && !baseline.reversed) {
      baseline.status = "No saved baseline for this folder pair. Earlier changes are unknown.";
      return baseline;
    }
    const void *data;
    ssize_t size;
    Check(saved.FindData("pairs", B_RAW_TYPE, &data, &size) == B_OK && size > 0,
          "Invalid comparison baseline.");
    std::string_view bytes(static_cast<const char *>(data), size);
    while (!bytes.empty()) {
      const auto end = bytes.find('\0');
      Check(end != bytes.npos && end > 0 && bytes.size() - end > 128, "Incomplete comparison baseline.");
      const auto hashes = bytes.substr(end + 1, 128);
      Check(hashes.find_first_not_of("0123456789abcdef") == hashes.npos &&
            baseline.pairs.emplace(bytes.substr(0, end), hashes).second, "Invalid saved file pair.");
      bytes.remove_prefix(end + 129);
    }
  } catch (const std::exception &error) {
    baseline.pairs.clear();
    baseline.status = std::string("Comparison history unavailable: ") + error.what();
  }
  return baseline;
}
}

CompareRows SelectComparisonRows(const CompareResult &result, const ComparisonHistory &history,
                                 bool showMatches, bool conflictsOnly, size_t limit) {
  if (!conflictsOnly || !history.hasBaseline)
    return SelectCompareRows(result, showMatches, limit);
  CompareRows selected;
  selected.total = history.conflicts.size();
  selected.indices.assign(history.conflicts.begin(),
                          history.conflicts.begin() + std::min(limit, selected.total));
  return selected;
}

CompareResult CompareWithBaseline(const CompareRequest &request, ComparisonHistory &history,
                                  const TransferControl &control) {
  history = {};
  std::optional<SavedBaseline> baseline;
  const auto snapshot = [&](const CompareResult &observed) -> const SavedBaseline & {
    if (!baseline)
      baseline = LoadBaseline(observed);
    return *baseline;
  };
  auto result = CompareFolders(request, control, [&](const CompareResult &observed, std::string_view name) {
    if (!BaselineScope(observed)) return false;
    const auto &pairs = snapshot(observed).pairs;
    return pairs.find(name) != pairs.end();
  });
  if (!BaselineEligible(result)) return result;
  const auto &saved = snapshot(result);
  history.version = saved.version;
  if (!saved.status.empty()) {
    history.summary = saved.status;
    return result;
  }
  history.hasBaseline = true;
  size_t counts[Unknown + 1] = {};
  history.labels.reserve(result.entries.size());
  for (const auto &entry : result.entries) {
    const auto found = saved.pairs.find(entry.relative);
    auto change = Unknown;
    if (found != saved.pairs.end()) {
      const std::string_view hashes = found->second;
      const auto storedLeft = hashes.substr(0, 64), storedRight = hashes.substr(64);
      change = saved.reversed ? Classify(entry, storedRight, storedLeft)
                              : Classify(entry, storedLeft, storedRight);
    }
    if (change == (result.rightToLeft ? RightOnly : LeftOnly) &&
        entry.leftHash != entry.rightHash && entry.inspectionPair)
      history.updateRows.push_back(history.labels.size());
    if (change == Diverged)
      history.conflicts.push_back(history.labels.size());
    history.labels.push_back(Labels[change]);
    ++counts[change];
  }
  history.summary = "Since saved baseline: two-sided conflicts: " + std::to_string(counts[Diverged]) + "; " +
    std::to_string(counts[LeftOnly]) + " left only, " + std::to_string(counts[RightOnly]) + " right only, " +
    std::to_string(counts[Converged]) + " converged, " + std::to_string(counts[Unchanged]) + " unchanged, " +
    std::to_string(counts[Unknown]) + " without paired hashes.";
  const auto missingLeft = counts[MissingLeft] + counts[MissingLeftChanged] + counts[MissingLeftUnchanged];
  const auto missingRight = counts[MissingRight] + counts[MissingRightChanged] + counts[MissingRightUnchanged];
  if (missingLeft || missingRight)
    history.summary += " Previously paired files now missing: " +
        std::to_string(missingLeft) + " on left, " + std::to_string(missingRight) +
        " on right. Review these rows before restoring a file.";
  return result;
}
std::string ApplyComparisonUpdate(const CompareResult &plan, size_t index, std::string_view expectedVersion,
                                  const std::function<std::string()> &update) {
  const auto path = CheckedSavePath(plan);
  PairWriter writer(path);
  auto saved = LoadBaseline(plan);
  Check(!expectedVersion.empty() && saved.status.empty() && saved.version == expectedVersion,
        "This folder pair's baseline changed or is unavailable. Compare again.");
  const auto &row = plan.entries.at(index);
  const auto found = saved.pairs.find(row.relative);
  Check(found != saved.pairs.end() && row.inspectionPair && row.leftHash != row.rightHash,
        "This is not a verified file pair.");
  const std::string_view prior = found->second;
  const auto left = prior.substr(saved.reversed ? 64 : 0, 64);
  const auto right = prior.substr(saved.reversed ? 0 : 64, 64);
  Check(Classify(row, left, right) == (plan.rightToLeft ? RightOnly : LeftOnly),
        "The selected row is not a one-sided update in this direction.");

  // Prepare the next record before mutating files. Preserve the two roots,
  // every unrelated record and its order, including conflict and missing rows.
  const void *data;
  ssize_t size;
  Check(saved.message.FindData("pairs", B_RAW_TYPE, &data, &size) == B_OK, "Missing baseline payload.");
  std::string bytes(static_cast<const char *>(data), size);
  const auto &hash = plan.rightToLeft ? row.rightHash : row.leftHash;
  for (size_t start = 0; start < bytes.size();) {
    const auto end = bytes.find('\0', start); // LoadBaseline validated all record boundaries.
    if (bytes.compare(start, end - start, row.relative) == 0) {
      bytes.replace(end + 1, 128, hash + hash);
      break;
    }
    start = end + 129;
  }
  Check(saved.message.ReplaceData("pairs", B_RAW_TYPE, bytes.data(), bytes.size()) == B_OK,
        "Cannot prepare the updated baseline.");
  const auto receipt = update();
  try {
    std::string current;
    ReadPair(path, current);
    Check(current == expectedVersion, "The prior baseline was changed outside this update.");
    SaveMessageStore(path, saved.message);
  } catch (const std::exception &error) {
    return receipt + "\nFile delivered; baseline save not confirmed: " + error.what();
  }
  return receipt + "\nOnly this file pair was advanced in the saved baseline.";
}
}
