// SPDX-License-Identifier: MIT
#include "CopyRulePreview.h"
#include "ManifestFiles.h"
#include "Sha256.h"
#include <algorithm>
#include <array>
#include <cstring>
#include <dirent.h>
#include <set>

namespace Listi {
const CopyRuleLabels &LabelsFor(CopyRule rule) {
  static constexpr CopyRuleLabels identical{"Skip verified identical files", "Skip verified matches",
      "Verified identical", "verified identical", "Skipped by verified-identical rule (SHA-256)."};
  static constexpr CopyRuleLabels newer{"Conflicts with newer destinations", "Skip newer destinations",
      "Destination newer", "newer destinations", "Skipped by newer-destination rule."};
  static constexpr CopyRuleLabels larger{"Conflicts with larger destinations", "Skip larger destinations",
      "Destination larger", "larger destinations", "Skipped by larger-destination rule."};
  static constexpr CopyRuleLabels smaller{"Conflicts with smaller destinations", "Skip smaller destinations",
      "Destination smaller", "smaller destinations", "Skipped by smaller-destination rule."};
  switch (rule) {
    case CopyRule::Identical: return identical;
    case CopyRule::DestinationNewer: return newer;
    case CopyRule::DestinationLarger: return larger;
    case CopyRule::DestinationSmaller: return smaller;
  }
  throw std::logic_error("Unknown copy rule.");
}
namespace {
using namespace ManifestFiles;
bool SameNode(const struct stat &a, const struct stat &b) {
  return a.st_dev == b.st_dev && a.st_ino == b.st_ino;
}
// Reserve only a small share of process descriptors, even across queue windows.
std::atomic<unsigned> pinnedPairs{0};
struct PinBudget {
  PinBudget() {
    static const unsigned limit = std::clamp<long>(sysconf(_SC_OPEN_MAX) / 16, 1, 128);
    if (pinnedPairs.fetch_add(1) >= limit) {
      --pinnedPairs;
      throw std::runtime_error("Live file identity limit reached; use ordinary conflict handling.");
    }
  }
  ~PinBudget() { --pinnedPairs; }
};
// A local stat supplies an explicit timestamp, including the Unix epoch.
int CompareModified(const timespec &destination, const timespec &source) {
  auto known = [](const timespec &stamp) {
    return stamp.tv_nsec >= 0 && stamp.tv_nsec < 1000000000;
  };
  Require(known(destination) && known(source), "Modification time unavailable.");
  if (destination.tv_sec != source.tv_sec) return destination.tv_sec > source.tv_sec ? 1 : -1;
  if (destination.tv_nsec == source.tv_nsec) return 0;
  return destination.tv_nsec > source.tv_nsec ? 1 : -1;
}
// A null result means the metadata does not disqualify this pair. Even then,
// both files must pass the existing content and identity checks.
const char *MetadataMismatch(CopyRule rule, const CopyPairRevision &revision) {
  const auto &source = revision.source, &destination = revision.destination;
  if (rule == CopyRule::DestinationNewer) {
    const int order = CompareModified(destination.st_mtim, source.st_mtim);
    if (order == 0) return "Same modification time";
    if (order < 0) return "Source newer";
  } else if (IsSizeRule(rule)) {
    Require(source.st_size >= 0 && destination.st_size >= 0, "File size unavailable.");
    if (destination.st_size == source.st_size) return "Same size";
    if (rule == CopyRule::DestinationLarger && destination.st_size < source.st_size)
      return "Destination smaller";
    if (rule == CopyRule::DestinationSmaller && destination.st_size > source.st_size)
      return "Destination larger";
  }
  return nullptr;
}
off_t ObservedSize(const struct stat &node) {
  return S_ISREG(node.st_mode) && node.st_size >= 0 ? node.st_size : -1;
}
struct ScanLimit : std::runtime_error { using std::runtime_error::runtime_error; };
struct Pair {
  std::string source, destination;
  CopyPairRevision revision;
};
void Current(const std::string &path, const struct stat &expected) {
  Available(path);
  struct stat now;
  Require(!lstat(path.c_str(), &now) && SameRevision(now, expected),
          "File or folder changed since observation.");
}
std::string ReadDigest(int fd, off_t size, const std::string &path, const std::function<bool()> &proceed) {
  Sha256 hash;
  std::array<char, 65536> buffer;
  for (off_t left = size; left > 0;) {
    if (!proceed()) throw Cancelled();
    auto n = read(fd, buffer.data(), std::min<off_t>(left, buffer.size()));
    if (n < 0 && errno == EINTR) continue;
    if (n < 0) SystemError("Read " + path);
    Require(n > 0, "File truncated during reading.");
    hash.Update(buffer.data(), n);
    left -= n;
  }
  return hash.Finish();
}
std::string Digest(const std::string &path, const struct stat &expected,
                   const std::function<bool()> &proceed) {
  Available(path);
  Descriptor fd(open(path.c_str(), O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC));
  if (fd.fd < 0) SystemError("Read " + path);
  struct stat before, after;
  Require(!fstat(fd.fd, &before) && SameRevision(before, expected) &&
          S_ISREG(before.st_mode) && before.st_size >= 0, "File changed before reading.");
  auto digest = ReadDigest(fd.fd, before.st_size, path, proceed);
  Require(!fstat(fd.fd, &after) && SameRevision(after, before), "File changed while reading.");
  Current(path, expected);
  return digest;
}
}

// Keep both nodes alive: a stat tuple alone cannot detect an inode recycled
// for a byte-identical replacement on a filesystem with coarse timestamps.
struct CopyRulePins {
  PinBudget budget;
  ManifestFiles::Descriptor source, destination;
  static int Open(const std::string &path, const struct stat &revision) {
    const int fd = open(path.c_str(), O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) ManifestFiles::SystemError("Pin " + path);
    struct stat node;
    if (fstat(fd, &node) || !ManifestFiles::SameRevision(node, revision)) {
      close(fd);
      throw std::runtime_error("File changed before its identity could be retained.");
    }
    return fd;
  }
  explicit CopyRulePins(const Pair &pair)
      : source(Open(pair.source, pair.revision.source)),
        destination(Open(pair.destination, pair.revision.destination)) {}
};

void CopyRulePreview::Offer(CopyRuleMatches offer) {
  std::lock_guard<std::mutex> lock(mutex);
  if (!closed) matches = std::move(offer);
}
bool CopyRulePreview::Accept(bool keepBoth) {
  std::lock_guard<std::mutex> lock(mutex);
  if (closed || accepted || matches.empty() || (keepBoth && rule == CopyRule::Identical)) return false;
  if (keepBoth)
    for (auto &item : matches) item.second.keepBoth = true;
  accepted = true;
  return true;
}
CopyRuleMatches CopyRulePreview::TakeMatches() {
  std::lock_guard<std::mutex> lock(mutex);
  if (!accepted) return {};
  return std::move(matches);
}
void CopyRulePreview::Close() {
  std::lock_guard<std::mutex> lock(mutex);
  closed = true;
  if (!accepted) matches.clear();
}
void CopyRulePreview::Expire() {
  std::lock_guard<std::mutex> lock(mutex);
  expired = true;
  matches.clear();
}

// stagedInput is the private, pinned read descriptor subsequently used to publish.
bool CopyRuleStageMatches(int fd, const CopyRuleMatch &match, const std::function<bool()> &proceed) {
  const auto digest = ReadDigest(fd, match.revision.source.st_size, "staged copy", proceed);
  if (lseek(fd, 0, SEEK_SET) != 0) ManifestFiles::SystemError("Rewind staged copy");
  return digest == match.sourceDigest;
}

bool StillMatchesCopyRule(const std::string &source, const CopyRuleMatch &match,
                          const std::function<bool()> &proceed) {
  try {
    if (!match.pins) return false;
    if (!proceed()) throw Cancelled();
    if (MetadataMismatch(match.rule, match.revision))
      return false;
    if (Digest(source, match.revision.source, proceed) != match.sourceDigest ||
        Digest(match.destination, match.revision.destination, proceed) != match.destinationDigest)
      return false;
    Current(source, match.revision.source);
    Current(match.destination, match.revision.destination);
    return true;
  } catch (const Cancelled &) { throw; }
    catch (const std::exception &) { return false; }
}

void InspectCopyConflicts(const Job &job, const std::string &activeRoot, const CopyConflict &at,
    const CopyPairRevision &atRevision, const std::map<std::string, CopyPairRevision> &roots,
    const std::function<EntryOutcome(const std::string &)> &pending,
    const std::function<bool(const std::string &, const std::string &, const struct stat &)> &merge,
    const std::function<bool()> &proceed, CopyRulePreview &preview, CopyRuleMatches *matches) {
  using namespace ManifestFiles;
  const std::string destination = Canonical(job.destination);
  const auto folderIdentity = Destination::Identity(destination, job.expectedDestination);
  PinnedDirectory anchor(job.destination, folderIdentity.st_dev, folderIdentity.st_ino, true);
  std::vector<Pair> files, folders;
  struct Comparison {
    size_t row;
    std::string sourceDigest, destinationDigest;
  };
  std::vector<Comparison> compared;
  std::set<std::pair<dev_t, ino_t>> selected;
  for (const auto &entry : roots) selected.emplace(entry.second.source.st_dev, entry.second.source.st_ino);
  for (const auto &sibling : job.siblingPasteSources)
    selected.emplace(sibling.second.device, sibling.second.inode);
  size_t visited = 0;
  auto scan = [&](auto &&self, const std::string &from, std::string to, unsigned depth) -> void {
    if (!proceed()) throw Cancelled();
    if (++visited > 20000 || depth > 64)
      throw ScanLimit("Scan limit reached at " + from + ". Preview incomplete.");
    const auto outcome = pending(from);
    if (outcome.status != "unprocessed") return;
    // Unvisited root rows are seeded with the requested folder spelling, but
    // Execute resolves that folder before deriving its actual destination.
    if (!outcome.destination.empty() &&
        (depth != 0 || outcome.destination != Join(job.destination, Leaf(from))))
      to = outcome.destination;
    if (from == at.source) to = at.destination;
    off_t sourceBytes = -1, destinationBytes = -1;
    const auto unknown = [&](const std::string &why) {
      preview.rows.push_back({from, to, "Unknown: " + why, sourceBytes, destinationBytes});
    };
    try {
      Available(from);
      CopyPairRevision pair{};
      const auto root = roots.find(from);
      const bool sourceKnown = lstat(from.c_str(), &pair.source) == 0;
      if (sourceKnown) sourceBytes = ObservedSize(pair.source);
      Available(to);
      const bool destinationKnown = lstat(to.c_str(), &pair.destination) == 0;
      const int destinationError = errno;
      if (destinationKnown) destinationBytes = ObservedSize(pair.destination);
      if (!sourceKnown) { unknown("source unavailable"); return; }
      if (!destinationKnown) {
        if (destinationError != ENOENT || from == at.source || (root != roots.end() && root->second.destination.st_mode))
          unknown("destination unavailable");
        return;
      }
      if (root != roots.end()) {
        const auto frozen = job.expectedSources.find(from);
        const auto &old = root->second;
        if ((frozen != job.expectedSources.end() &&
             (pair.source.st_dev != frozen->second.device || int64_t(pair.source.st_ino) != frozen->second.inode)) ||
            !SameNode(pair.source, old.source) || !SameNode(pair.destination, old.destination) ||
            (S_ISREG(pair.source.st_mode) && !SameRevision(pair.source, old.source)) ||
            (S_ISREG(pair.destination.st_mode) && !SameRevision(pair.destination, old.destination))) {
          unknown("selection or destination changed since the copy started"); return;
        }
      }
      if (from == at.source && (!SameRevision(atRevision.source, pair.source) ||
                                !SameRevision(atRevision.destination, pair.destination))) {
        unknown("current conflict changed"); return;
      }
      if (selected.count({pair.destination.st_dev, pair.destination.st_ino}) ||
          SameNode(pair.source, pair.destination)) {
        unknown("destination is a source"); return;
      }
      if (S_ISREG(pair.source.st_mode) && S_ISREG(pair.destination.st_mode)) {
        files.push_back({from, to, pair});
        return;
      }
      if (!S_ISDIR(pair.source.st_mode) || !S_ISDIR(pair.destination.st_mode)) {
        unknown("not a regular-file pair"); return;
      }
      if (!merge(from, to, pair.destination) || (pair.destination.st_mode & 0077 & ~pair.source.st_mode)) {
        unknown("folder merge is not confirmed"); return;
      }
      folders.push_back({from, to, pair});
      const int fd = open(from.c_str(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
      if (fd < 0) { unknown("folder cannot be opened"); return; }
      DIR *raw = fdopendir(fd);
      if (!raw) { close(fd); unknown("folder cannot be listed"); return; }
      std::unique_ptr<DIR, decltype(&closedir)> dir(raw, closedir);
      Current(from, pair.source);
      for (;;) {
        errno = 0;
        auto entry = readdir(raw);
        if (!entry) { if (errno) unknown("folder listing incomplete"); break; }
        if (strcmp(entry->d_name, ".") && strcmp(entry->d_name, ".."))
          self(self, Join(from, entry->d_name), Join(to, entry->d_name), depth + 1);
      }
    } catch (const Cancelled &) {
      throw;
    } catch (const ScanLimit &) {
      throw;
    } catch (const std::exception &error) {
      unknown(error.what());
    }
  };
  const auto start = std::find(job.sources.begin(), job.sources.end(), activeRoot);
  Require(start != job.sources.end(), "Current selection no longer available.");
  for (auto it = start; it != job.sources.end(); ++it)
    scan(scan, *it, Join(destination, Leaf(*it)), 0);
  const char *matchedLabel = LabelsFor(preview.rule).matched;
  for (const auto &pair : files) {
    if (!proceed()) throw Cancelled();
    CopyRuleRow row{pair.source, pair.destination, {}, ObservedSize(pair.revision.source),
                    ObservedSize(pair.revision.destination)};
    Comparison checked{preview.rows.size(), {}, {}};
    try {
      if (const auto *mismatch = MetadataMismatch(preview.rule, pair.revision)) {
        row.result = mismatch;
      } else {
        auto source = Digest(pair.source, pair.revision.source, proceed);
        auto destination = Digest(pair.destination, pair.revision.destination, proceed);
        if (preview.rule != CopyRule::Identical || source == destination) {
          row.result = matchedLabel;
          checked.sourceDigest = std::move(source);
          checked.destinationDigest = std::move(destination);
        } else {
          row.result = "Different";
        }
      }
    } catch (const Cancelled &) { throw; }
      catch (const std::exception &error) { row.result = std::string("Unknown: ") + error.what(); }
    compared.push_back(std::move(checked));
    preview.rows.push_back(std::move(row));
  }
  // Recheck potential matches against the recorded digest. A same-size edit
  // within one filesystem timestamp tick can leave the revision tuple unchanged.
  for (size_t i = 0; i < files.size(); ++i) {
    if (compared[i].sourceDigest.empty()) continue;
    const auto &pair = files[i];
    try {
      if (Digest(pair.source, pair.revision.source, proceed) != compared[i].sourceDigest ||
          Digest(pair.destination, pair.revision.destination, proceed) != compared[i].destinationDigest)
        preview.rows[compared[i].row].result = "Unknown: file contents changed during comparison";
    } catch (const Cancelled &) { throw; }
      catch (const std::exception &error) {
        preview.rows[compared[i].row].result = std::string("Unknown: ") + error.what();
      }
  }
  // Recheck early files and directory membership after later hashes finish.
  try {
    anchor.Verify();
  } catch (const std::exception &error) {
    for (auto &row : preview.rows) row.result = "Unknown: destination folder changed";
    preview.error = std::string("Incomplete preview: ") + error.what();
    return;
  }
  for (const auto &folder : folders) {
    if (!proceed()) throw Cancelled();
    try {
      Current(folder.source, folder.revision.source);
      Current(folder.destination, folder.revision.destination);
    } catch (const std::exception &error) {
      const std::string prefix = folder.source + "/";
      for (auto &row : preview.rows)
        if (row.source.compare(0, prefix.size(), prefix) == 0)
          row.result = "Unknown: containing folder changed";
      preview.rows.push_back({folder.source, folder.destination,
                              std::string("Unknown: ") + error.what()});
    }
  }
  for (size_t i = 0; i < files.size(); ++i) {
    if (!proceed()) throw Cancelled();
    try {
      Current(files[i].source, files[i].revision.source);
      Current(files[i].destination, files[i].revision.destination);
    } catch (const std::exception &error) {
      preview.rows[compared[i].row].result = std::string("Unknown: ") + error.what();
    }
    if (preview.rows[compared[i].row].result == matchedLabel) {
      try {
        if (matches) {
          auto pins = std::make_shared<CopyRulePins>(files[i]);
          matches->emplace(files[i].source, CopyRuleMatch{preview.rule, files[i].destination,
                           compared[i].sourceDigest, compared[i].destinationDigest, files[i].revision, std::move(pins)});
        }
        ++preview.matchCount;
      } catch (const std::exception &error) {
        preview.rows[compared[i].row].result = std::string("Unknown: ") + error.what();
      }
    }
  }
}
}
