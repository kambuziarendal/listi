// SPDX-License-Identifier: MIT
#include "FolderCompare.h"
#include "DisplayPathBytes.h"
#include "GitHubFile.h"
#include "GitHubEpoch.h"
#include "ArchiveVolumes.h"
#include "ArchiveBackend.h"
#include "Sha256.h"
#include "ManifestFiles.h"
#include "NamePattern.h"
#include "PlainUtf8.h"
#include "PreviewPinBudget.h"
#include "UnavailableVolume.h"
#include "Utf8Prefix.h"
#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <iterator>
#include <map>
#include <limits.h>
#include <cstdlib>
#include <set>
#include <string_view>
#include <strings.h>
#include <tuple>
#include <sys/stat.h>
#include <unistd.h>
namespace Listi {
namespace {
void Need(bool ok, const std::string &s) {
  if (!ok)
    throw std::runtime_error(s);
}
struct Item {
  FileEntry entry;
  struct stat native {};
  bool local = false, pruned = false;
  bool fromMlsd = false;
  bool hashedSftpRevision = false;
  ListingMethod listing = ListingMethod::Provider;
  std::string link;
  std::weak_ptr<const PinnedDirectory> copyPin;
};
using Tree = std::map<std::string, Item>;
bool Stable(const struct stat &a, const struct stat &b) {
  return a.st_dev == b.st_dev && a.st_ino == b.st_ino &&
         a.st_mode == b.st_mode && a.st_size == b.st_size &&
         a.st_mtim.tv_sec == b.st_mtim.tv_sec &&
         a.st_mtim.tv_nsec == b.st_mtim.tv_nsec &&
         a.st_ctim.tv_sec == b.st_ctim.tv_sec &&
         a.st_ctim.tv_nsec == b.st_ctim.tv_nsec;
}
// Hold the observed nodes so an unlinked entry cannot recycle its identity.
struct HeldComparedDirectory : PinnedDirectory {
  PreviewPinBudget budget;
  explicit HeldComparedDirectory(const Item &item)
      : PinnedDirectory(item.entry.path, item.native.st_dev, item.native.st_ino) {}
};
std::vector<std::shared_ptr<const PinnedDirectory>> HoldParents(Tree &tree,
                                                               std::string path) {
  std::vector<std::shared_ptr<const PinnedDirectory>> parents;
  for (;;) {
    auto &item = tree.at(path);
    auto pin = item.copyPin.lock();
    if (!pin) {
      pin = std::make_shared<HeldComparedDirectory>(item);
      item.copyPin = pin;
    }
    parents.push_back(std::move(pin));
    if (path.empty())
      break;
    const auto slash = path.rfind('/');
    path = slash == std::string::npos ? "" : path.substr(0, slash);
  }
  std::reverse(parents.begin(), parents.end());
  return parents;
}

struct HeldComparedFile : ComparedFile {
  PreviewPinBudget budget;
  ManifestFiles::Descriptor source;
  struct OriginalPin {
    PreviewPinBudget budget;
    ManifestFiles::Descriptor node;
    explicit OriginalPin(const Item &file)
        : node(open(file.entry.path.c_str(), O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC)) {
      struct stat current;
      Need(node.fd >= 0 && !fstat(node.fd, &current) && Stable(file.native, current),
           "Cannot retain the compared destination identity.");
    }
  };
  std::unique_ptr<OriginalPin> original;
  HeldComparedFile(const Item &file, Tree &left, Tree &right,
                   const std::string &immediate, const std::string &existing)
      : source(file.local ? open(file.entry.path.c_str(), O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC) : -1) {
    if (!file.local)
      remoteEntry = file.entry;
    else {
      struct stat current;
      Need(source.fd >= 0 && !fstat(source.fd, &current) && Stable(file.native, current),
           "Cannot retain the compared source identity.");
      revision = file.native;
      sourceParents = HoldParents(left, immediate);
    }
    destinationParents = HoldParents(right, existing);
    for (auto name = immediate; name != existing;) {
      missingFolders.push_back(name);
      const auto slash = name.rfind('/');
      name = slash == std::string::npos ? "" : name.substr(0, slash);
    }
    std::reverse(missingFolders.begin(), missingFolders.end());
  }
};
Item Inspect(FileEntry e) {
  Need(!e.sizeKnown || e.size >= 0,
       "Invalid file size reported for: " + e.path);
  Item i;
  i.entry = e;
  i.local = ParseLocation(e.path).Local();
  if (i.local) {
    Need(!lstat(e.path.c_str(), &i.native),
         "Could not inspect " + e.path + ": " + strerror(errno));
    Need(e.directory == bool(S_ISDIR(i.native.st_mode)) &&
             e.link == bool(S_ISLNK(i.native.st_mode)) &&
             (!e.sizeKnown || e.size == i.native.st_size),
         "Entry changed while listing: " + e.path);
    if (e.link) {
      std::vector<char> target(65536);
      auto n = readlink(e.path.c_str(), target.data(), target.size());
      Need(n >= 0 && size_t(n) < target.size(),
           "Could not read link: " + e.path);
      i.link.assign(target.data(), n);
    }
  }
  return i;
}
Tree Scan(std::string root, size_t limit, const TransferControl &control,
          const std::optional<NamePattern> &ignoreDirectories) {
  // lstat("link/") follows the directory link even though lstat("link")
  // identifies the selected entry. Keep trailing slash spelling equivalent.
  const auto location = ParseLocation(root);
  if (location.Local())
    while (root.size() > 1 && root.back() == '/')
      root.pop_back();
  control.Check();
  Need(!InterruptedVolumes().ContainsResolved(root),
       root + ": " + kUnavailableVolumeText);
  FileEntry first;
  Need(StatFile(root, first, control) && first.directory && !first.link,
       "Choose an existing folder, not a symbolic link: " + root);
  first.path = root;
  Tree out;
  out.emplace("", Inspect(first));
  struct Pending {
    std::string path, relative;
    unsigned depth;
  };
  std::vector<Pending> pending{{root, "", 0}};
  while (!pending.empty()) {
    control.Check();
    auto p = pending.back();
    pending.pop_back();
    Need(p.depth < 256,
         "Folder nesting limit reached. Comparison is incomplete.");
    std::vector<std::string> omitted;
    auto &directory = out.at(p.relative);
    auto entries = location.GitHub() ? ListGitHubTree(directory.entry, control) :
                   ListFiles(p.path, control, &omitted, &directory.listing);
    if (!omitted.empty())
      throw std::runtime_error(omitted.front() + ": " + kUnavailableVolumeText);
    for (auto &e : entries) {
      control.Check();
      Need(!e.name.empty() && e.name != "." && e.name != ".." &&
               e.name.find('/') == std::string::npos,
           "Ambiguous name in folder listing.");
      auto relative = p.relative.empty() ? e.name : p.relative + "/" + e.name;
      e.path = ChildLocation(p.path, e.name);
      Need(out.size() - 1 < limit, // The root is only a validation sentinel.
           "Entry limit reached. Comparison is incomplete.");
      auto item = Inspect(e);
      // Remember the boundary entry for final validation and file/directory
      // conflicts, but do not list the contents of an excluded directory.
      const bool isDirectory = e.directory && !e.link;
      const bool pruned = isDirectory && ignoreDirectories && ignoreDirectories->Matches(e.name);
      item.pruned = pruned;
      item.fromMlsd = directory.listing == ListingMethod::FtpMlsd;
      Need(out.emplace(relative, std::move(item)).second,
           "Duplicate name in folder listing: " + relative);
      if (isDirectory && !pruned)
        pending.push_back({e.path, relative, p.depth + 1});
    }
  }
  return out;
}
Tree::const_iterator ExistingParent(const Tree &tree, std::string name) {
  // For a missing subtree only the first absent component needs checking.
  for (;;) {
    auto slash = name.rfind('/');
    name.resize(slash == std::string::npos ? 0 : slash);
    auto parent = tree.find(name);
    if (parent != tree.end())
      return parent;
  }
}
using CaseCollisions = std::map<std::string_view, std::string_view>;
CaseCollisions FindCaseCollisions(const std::set<std::string> &names,
                                  const TransferControl &control) {
  std::map<std::string, std::string_view> firstSpelling;
  CaseCollisions collisions;
  for (const auto &name : names) {
    control.Check();
    auto key = name;
    // Only siblings compete. Preserve the parent's exact spelling and fold
    // only ASCII letters in the leaf, without guessing the volume's rules.
    const auto slash = key.rfind('/');
    for (size_t i = slash == key.npos ? 0 : slash + 1; i < key.size(); ++i) {
      auto &c = key[i];
      if (c >= 'A' && c <= 'Z')
        c += 'a' - 'A';
    }
    const auto [first, inserted] = firstSpelling.try_emplace(std::move(key), name);
    if (!inserted) {
      collisions.try_emplace(first->second, name);
      collisions.emplace(name, first->second);
    }
  }
  return collisions;
}
CaseCollisions::const_iterator FindCaseCollision(const CaseCollisions &collisions,
                                                std::string_view name) {
  if (collisions.empty())
    return collisions.end();
  for (;;) {
    const auto found = collisions.find(name);
    if (found != collisions.end())
      return found;
    const auto slash = name.rfind('/');
    if (slash == name.npos)
      return collisions.end();
    name = name.substr(0, slash);
  }
}
void CheckUnlistedFtpName(CompareEntry &entry, const Tree::value_type &parent,
                          const std::string &leaf, bool onlyRight, bool &supported,
                          const TransferControl &control) {
  // Do not probe through an ancestor missing from the listing.
  if ((parent.first.empty() ? leaf : parent.first + "/" + leaf) != entry.relative)
    return;
  try {
    FileEntry remote;
    const auto path = ChildLocation(parent.second.entry.path, leaf);
    switch (LookupFtpName(ParseLocation(path), remote, control)) {
    case FtpLookup::Missing:
      entry.state = onlyRight ? CompareState::OnlyRight : CompareState::OnlyLeft;
      entry.detail = "FTP confirmed that this exact name is missing.";
      break;
    case FtpLookup::Found:
      entry.detail = "The FTP name exists but was not listed. Contents were not compared.";
      break;
    case FtpLookup::Unsupported:
      supported = false;
      break;
    }
  } catch (const Cancelled &) {
    throw;
  } catch (const std::runtime_error &error) {
    entry.detail = std::string("FTP absence not verified: ") + error.what();
  }
}
bool ContainsNestedRoot(const Tree &tree, const struct stat &root) {
  // Match filesystem identities, not spelling. A parent path can be reached
  // through an alias even though the selected root is not itself a symlink.
  return std::any_of(std::next(tree.begin()), tree.end(), [&](const auto &row) {
    const auto &node = row.second.native;
    return S_ISDIR(node.st_mode) && node.st_dev == root.st_dev &&
           node.st_ino == root.st_ino;
  });
}
bool CanonicallyNested(const Item &left, const Item &right) {
  // The inventory cannot witness a selected root below an excluded directory.
  const auto a = ManifestFiles::Canonical(left.entry.path);
  const auto b = ManifestFiles::Canonical(right.entry.path);
  const auto contains = [](const std::string &base, const std::string &child) {
    const auto prefix = base == "/" ? base : base + "/";
    return child.size() > base.size() && child.compare(0, prefix.size(), prefix) == 0;
  };
  return contains(a, b) || contains(b, a);
}
void ValidateExclusionGlob(const std::string &glob) {
  Need(glob.size() <= 256 && glob.find('/') == std::string::npos &&
           glob.find('\0') == std::string::npos,
       "Enter one name glob per field, at most 256 bytes and without a slash.");
}
const char *LocalEntryKind(mode_t mode) {
  switch (mode & S_IFMT) {
  case S_IFREG: return "regular file";
  case S_IFDIR: return "directory";
  case S_IFLNK: return "symbolic link";
  case S_IFIFO: return "FIFO (named pipe)";
  case S_IFSOCK: return "socket";
  case S_IFCHR: return "character device";
  case S_IFBLK: return "block device";
  default: return "other filesystem entry";
  }
}
ComparePlan PlanForPair(CompareState state) {
  switch (state) {
  case CompareState::TypeDifferent:
  case CompareState::SizeDifferent:
  case CompareState::ContentDifferent:
  case CompareState::LinkTargetDifferent:
    return ComparePlan::Conflict;
  case CompareState::SizeMatch:
    return ComparePlan::UncheckedContent;
  case CompareState::PermissionsDifferent:
  case CompareState::ModificationTimesDifferent:
  case CompareState::PermissionsAndModificationTimesDifferent:
  case CompareState::Unverified:
  case CompareState::Error:
    return ComparePlan::Review;
  default:
    return ComparePlan::None;
  }
}
bool OutsideTimeTolerance(timespec a, timespec b, ModificationTimeCheck tolerance) {
  if (std::tie(a.tv_sec, a.tv_nsec) > std::tie(b.tv_sec, b.tv_nsec))
    std::swap(a, b);
  // Subtract in unsigned space to avoid overflow on widely separated dates.
  const auto seconds = static_cast<uint64_t>(b.tv_sec) - static_cast<uint64_t>(a.tv_sec);
  const auto limit = static_cast<uint64_t>(tolerance);
  return seconds > limit || (seconds == limit && b.tv_nsec > a.tv_nsec);
}
std::string FormatModificationTime(const timespec &time) {
  tm utc{};
  char calendar[48], fraction[32];
  snprintf(fraction, sizeof(fraction), ".%09ld", static_cast<long>(time.tv_nsec));
  if (gmtime_r(&time.tv_sec, &utc) &&
      strftime(calendar, sizeof(calendar), "%Y-%m-%d %H:%M:%S", &utc))
    return std::string(calendar) + fraction + " UTC";
  return std::to_string(time.tv_sec) + " Unix seconds + " +
         std::to_string(time.tv_nsec) + " nanoseconds";
}
void CompareVerifiedMetadata(CompareEntry &entry, const struct stat &left,
                             const struct stat &right, const CompareResult &result) {
  const auto leftMode = static_cast<unsigned>(left.st_mode & 07777);
  const auto rightMode = static_cast<unsigned>(right.st_mode & 07777);
  const bool modeDiffers = result.comparePermissions && leftMode != rightMode;
  const bool timeDiffers = result.modificationTimes != ModificationTimeCheck::Off &&
      OutsideTimeTolerance(left.st_mtim, right.st_mtim, result.modificationTimes);
  if (modeDiffers) {
    char modes[80];
    snprintf(modes, sizeof(modes), "Permissions (octal): left %04o, right %04o.",
             leftMode, rightMode);
    entry.detail = modes;
    entry.state = CompareState::PermissionsDifferent;
  }
  if (timeDiffers) {
    if (modeDiffers)
      entry.detail += "\n";
    entry.detail += "Modified left: " + FormatModificationTime(left.st_mtim) +
                    "\nModified right: " + FormatModificationTime(right.st_mtim);
    entry.state = modeDiffers ? CompareState::PermissionsAndModificationTimesDifferent
                              : CompareState::ModificationTimesDifferent;
  }
}
bool Same(const Item &a, const Item &b) {
  if (a.local && b.local)
    return Stable(a.native, b.native) && a.link == b.link;
  return a.entry.SameRevision(b.entry);
}
// READDIR and LSTAT can return different subsets of the SFTP v3 fields.
bool MatchesListedFields(const FileEntry &listed, const FileEntry &current) {
  return listed.directory == current.directory && listed.link == current.link &&
         (!listed.sizeKnown || (current.sizeKnown && listed.size == current.size)) &&
         (!listed.modifiedKnown || listed.SameModification(current)) &&
         (!listed.permissionsKnown ||
          (current.permissionsKnown && listed.permissions == current.permissions)) &&
         (listed.providerIdentity.empty() || listed.providerIdentity == current.providerIdentity);
}
bool MatchesFinalScan(const Item &before, const Item &after, const TransferControl &control) {
  if (!before.hashedSftpRevision)
    return Same(before, after);
  if (MatchesListedFields(before.entry, after.entry))
    return true;
  // A sparse final READDIR must not discard the revision used for hashing.
  // Both observations must agree with the same final LSTAT.
  FileEntry current;
  return StatFile(before.entry.path, current, control) &&
         MatchesListedFields(before.entry, current) && MatchesListedFields(after.entry, current);
}
void Validate(const Tree &before, const Tree &after, const TransferControl &control) {
  Need(before.size() == after.size(),
       "A folder changed during comparison. Run it again.");
  for (const auto &p : before) {
    control.Check();
    auto f = after.find(p.first);
    Need(f != after.end() && p.second.listing == f->second.listing &&
             p.second.pruned == f->second.pruned &&
             MatchesFinalScan(p.second, f->second, control),
         "An entry changed during comparison: " + p.second.entry.path);
  }
}
std::string Digest(Item &i, const TransferControl &control) {
  if (i.local) {
    struct stat now;
    Need(!lstat(i.entry.path.c_str(), &now) && Stable(i.native, now),
         "File changed before reading: " + i.entry.path);
    Need(S_ISREG(now.st_mode),
         "Special file cannot be compared: " + i.entry.path);
  }
  Item expected = i;
  const bool sftp = ParseLocation(i.entry.path).scheme == "sftp";
  if (sftp) {
    FileEntry before;
    Need(StatFile(i.entry.path, before, control) && MatchesListedFields(i.entry, before),
         "File changed before reading: " + i.entry.path);
    expected = Inspect(before);
  }
  Sha256 hash;
  uint64_t count = 0;
  auto readControl = control;
  const bool github = ParseLocation(i.entry.path).GitHub();
  if (github) readControl.gitBlob = &i.entry;
  const auto update = [&](const char *p, size_t n) {
    control.Check();
    hash.Update(p, n);
    count += n;
  };
  if (i.local)
    ReadLocalFile(i.entry.path, i.native, update, readControl);
  else
    ReadFile(i.entry.path, update, readControl);
  Need(!expected.entry.sizeKnown || count == uint64_t(expected.entry.size),
       "Byte count changed while reading: " + i.entry.path);
  if (github) return hash.Finish(); // Immutable listed blob; the tree is rechecked below.
  FileEntry after;
  const bool found = i.fromMlsd
      ? RecheckFtpListingEntry(ParseLocation(i.entry.path), after, control)
      : StatFile(i.entry.path, after, control);
  Need(found && Same(expected, Inspect(after)),
       "File changed while reading: " + i.entry.path);
  if (sftp) {
    i.entry = std::move(expected.entry);
    i.hashedSftpRevision = true;
  }
  return hash.Finish();
}
std::string ArchiveGuard(const std::string &root) {
  auto location = ParseLocation(root);
  if (location.Archive() && InterruptedVolumes().ContainsResolved(root))
    throw std::runtime_error(root + ": " + kUnavailableVolumeText);
  return location.Archive() ? FindArchiveVolumes(location.archive).Fingerprint()
                            : std::string();
}
} // namespace
const char *CompareLabel(CompareState s) {
  switch (s) {
  case CompareState::OnlyLeft:
    return "Only in left";
  case CompareState::OnlyRight:
    return "Only in right";
  case CompareState::TypeDifferent:
    return "Different entry types";
  case CompareState::PotentialCaseCollision:
    return "Potential case collision";
  case CompareState::SizeDifferent:
    return "Different sizes";
  case CompareState::ContentDifferent:
    return "Different content";
  case CompareState::SizeMatch:
    return "Same size, content unchecked";
  case CompareState::Verified:
    return "SHA-256 match";
  case CompareState::PermissionsDifferent:
    return "SHA-256 match, permissions differ";
  case CompareState::ModificationTimesDifferent:
    return "SHA-256 match, modified times differ";
  case CompareState::PermissionsAndModificationTimesDifferent:
    return "SHA-256 match, modes and times differ";
  case CompareState::DirectoryMatch:
    return "Folder in both";
  case CompareState::LinkMatch:
    return "Same link target (not followed)";
  case CompareState::LinkTargetDifferent:
    return "Different link targets (not followed)";
  case CompareState::Unverified:
    return "Not verified";
  case CompareState::Error:
    return "Read/check error";
  }
  return "Unknown";
}
bool CompareMatch(CompareState s) {
  return s == CompareState::Verified || s == CompareState::SizeMatch ||
         s == CompareState::DirectoryMatch || s == CompareState::LinkMatch;
}
const char *ComparePlanLabel(ComparePlan plan) {
  switch (plan) {
  case ComparePlan::CopyFile:
    return "Copy candidate";
  case ComparePlan::CopyAlongside:
    return "Copy alongside (.incoming)";
  case ComparePlan::MissingFolder:
    return "Missing folder";
  case ComparePlan::CreateEmptyFolder:
    return "Create empty folder";
  case ComparePlan::MissingLocalFile:
    return "Missing local file";
  case ComparePlan::LocalNotListed:
    return "Keep local: not listed on FTP";
  case ComparePlan::KeepLeft:
    return "Keep on left";
  case ComparePlan::KeepRight:
    return "Keep on right";
  case ComparePlan::Conflict:
    return "Conflict: review";
  case ComparePlan::UncheckedContent:
    return "Contents unchecked";
  case ComparePlan::Review:
    return "Not planned: review";
  case ComparePlan::None:
    return "";
  }
  return "";
}
CompareRows SelectCompareRows(const CompareResult &result, bool showMatches,
                              size_t limit) {
  const auto &entries = result.entries;
  const size_t nonmatching = std::count_if(
      entries.begin(), entries.end(),
      [](const CompareEntry &entry) { return !CompareMatch(entry.state); });
  CompareRows selected;
  selected.total = showMatches ? entries.size() : nonmatching;
  selected.indices.reserve(std::min(limit, selected.total));
  // Reserve space for differences and unverified entries before adding matches.
  size_t matchingSlots = showMatches ? limit - std::min(limit, nonmatching) : 0;
  for (size_t i = 0; i < entries.size() && selected.indices.size() < limit;
       ++i) {
    if (CompareMatch(entries[i].state)) {
      if (!matchingSlots)
        continue;
      --matchingSlots;
    }
    selected.indices.push_back(i);
  }
  return selected;
}
void CompareCriteria::Validate() const {
  ValidateExclusionGlob(ignoreGlob);
  ValidateExclusionGlob(ignoreDirectoryGlob);
  Need(modificationTimes >= ModificationTimeCheck::Off &&
           modificationTimes <= ModificationTimeCheck::TwoSeconds,
       "Choose exact, one-second or two-second modification time comparison.");
  Need(checksum || (!comparePermissions && modificationTimes == ModificationTimeCheck::Off),
       "Permission and modification time checks require SHA-256.");
}
CompareResult CompareFolders(const CompareRequest &r,
                             const TransferControl &requestControl,
                             const PreviouslyPairedFile &previouslyPaired) {
  SftpSessions sessions;
  auto control = requestControl;
  control.sftpSessions = &sessions;
  CompareResult result;
  result.checksum = r.checksum;
  result.projectCopies = r.projectCopies;
  result.rightToLeft = r.rightToLeft;
  bool finalChecksPassed = false;
  try {
    const auto leftLocation = ParseLocation(r.left), rightLocation = ParseLocation(r.right);
    r.Criteria().Validate();
    if (r.comparePermissions) {
      Need(leftLocation.Local() && rightLocation.Local() && !r.projectCopies && r.checksum,
           "Permission checks require an ordinary SHA-256 comparison of two local folders.");
      result.comparePermissions = true;
    }
    if (r.modificationTimes != ModificationTimeCheck::Off) {
      Need(leftLocation.Local() && rightLocation.Local() && !r.projectCopies && r.checksum,
           "Modification time checks require an ordinary SHA-256 comparison of two local folders.");
      result.modificationTimes = r.modificationTimes;
    }
    std::optional<NamePattern> ignore, ignoreDirectories;
    if (!r.ignoreGlob.empty() || !r.ignoreDirectoryGlob.empty()) {
      Need(leftLocation.Local() && rightLocation.Local() && !r.projectCopies,
           "Name exclusions are available only for ordinary comparisons of two local folders.");
      if (!r.ignoreGlob.empty())
        ignore.emplace(r.ignoreGlob);
      if (!r.ignoreDirectoryGlob.empty())
        ignoreDirectories.emplace(r.ignoreDirectoryGlob);
      result.ignoreGlob = r.ignoreGlob;
      result.ignoreDirectoryGlob = r.ignoreDirectoryGlob;
    }
    if (r.projectCopies)
      Need(r.checksum && leftLocation.Local() && rightLocation.Local(),
           "Choose two local folders for a project copy plan.");
    const bool gitHubPlan = (leftLocation.GitHub() && rightLocation.Local()) ||
                            (rightLocation.GitHub() && leftLocation.Local());
    if (gitHubPlan) {
      result.planScope = ComparePlanScope::GitHubToLocal;
      result.rightToLeft = rightLocation.GitHub();
    }
    GitHubSnapshot gitSnapshot;
    if (gitHubPlan && r.collectGhosts) control.gitSnapshot = &gitSnapshot;
    const auto epoch = gitHubEpoch.load();
    if (leftLocation.GitHub() || rightLocation.GitHub()) {
      const auto purge = GitHubObservations::privatePurge.load();
      control.proceed = [&requestControl, epoch, purge] {
        return epoch == gitHubEpoch.load() && purge == GitHubObservations::privatePurge.load() &&
               (!requestControl.proceed || requestControl.proceed());
      };
    }
    if (leftLocation.Local() && rightLocation.Local())
      result.planScope = ComparePlanScope::Local;
    const auto &source = result.rightToLeft ? rightLocation : leftLocation;
    const auto &destination = result.rightToLeft ? leftLocation : rightLocation;
    std::shared_ptr<FtpSnapshot> ftp;
    if (source.scheme == "ftp" && destination.Local()) {
      result.planScope = ComparePlanScope::FtpToLocal;
      if (r.collectGhosts) {
        ftp = FtpSnapshot::Start(source);
        control.ftpSnapshot = ftp.get();
      }
    }
    Need(r.entryLimit > 0 && !r.left.empty() && !r.right.empty(),
         "Choose two folders to compare.");
    auto leftGuard = ArchiveGuard(r.left), rightGuard = ArchiveGuard(r.right);
    const auto &version = result.rightToLeft ? rightGuard : leftGuard;
    std::optional<ArchiveVolumes> tar;
    if (r.collectGhosts && source.Archive() && destination.Local() && source.archive.size() > 4 &&
        !strcasecmp(source.archive.c_str() + source.archive.size() - 4, ".tar")) {
      auto captured = FindArchiveVolumes(source.archive);
      Need(captured.kind == ArchiveVolumes::Single && captured.files.size() == 1 &&
               captured.Fingerprint() == version,
           "The TAR changed during comparison. Run it again.");
      auto probe = control;
      probe.archiveVersion = &version;
      if (LibarchiveIsCompletePlainTar(source.archive, probe)) {
        tar = std::move(captured);
        control.archiveVersion = &version;
      }
    }
    auto left = Scan(r.left, r.entryLimit, control, ignoreDirectories),
         right = Scan(r.right, r.entryLimit, control, ignoreDirectories);
    if (result.planScope == ComparePlanScope::Local &&
        (ContainsNestedRoot(left, right.at("").native) ||
         ContainsNestedRoot(right, left.at("").native) ||
         (ignoreDirectories && CanonicallyNested(left.at(""), right.at("")))))
      result.planScope = ComparePlanScope::Overlapping;
    if (r.projectCopies)
      Need(result.planScope == ComparePlanScope::Local &&
               (left.at("").native.st_dev != right.at("").native.st_dev ||
                left.at("").native.st_ino != right.at("").native.st_ino),
           "Choose separate, non-overlapping project folders.");
    if (source.Archive() && destination.Local() && source.archive.size() > 4 &&
        !strcasecmp(source.archive.c_str() + source.archive.size() - 4, ".zip")) {
      auto probe = control;
      probe.archiveVersion = &version;
      if (LibarchiveIsZip(source.archive, probe)) {
        result.zipVersion = version;
        result.planScope = ComparePlanScope::ZipToLocal;
      }
    }
    if (result.HasPlan() || tar) {
      auto freeze = [](const Item &root) {
        if (!root.local) return ComparedFolder{root.entry.path, root.entry.path};
        char canonical[PATH_MAX];
        Need(realpath(root.entry.path.c_str(), canonical), "Cannot locate comparison root.");
        ComparedFolder folder{root.entry.path, canonical, root.native.st_dev, root.native.st_ino};
#ifdef __HAIKU__
        folder.created = root.native.st_crtim;
#endif
        return folder;
      };
      if (gitHubPlan)
        result.gitHubTreeIdentity = (result.rightToLeft ? right : left).at("").entry.providerIdentity;
      result.leftFolder = freeze(left.at(""));
      result.rightFolder = freeze(right.at(""));
    }
    std::set<std::string> names;
    for (auto &p : left)
      if (!p.first.empty())
        names.insert(p.first);
    for (auto &p : right)
      if (!p.first.empty())
        names.insert(p.first);
    const auto caseCollisions = leftLocation.Local() && rightLocation.Local() && !r.projectCopies
        ? FindCaseCollisions(names, control) : CaseCollisions{};
    bool ftpExactLookup = true, ftpCandidatesChecked = true;
    for (auto &name : names) {
      control.Check();
      const auto a = left.find(name), b = right.find(name);
      if (ignoreDirectories && (a == left.end() || a->second.pruned) &&
          (b == right.end() || b->second.pruned)) {
        ++result.ignoredDirectories;
        continue;
      }
      // Keep directories, special entries and type conflicts visible. Keep
      // the scanned inventory for validation and overlap checks, but exclude
      // matching regular files before making any rows or copy candidates.
      if (ignore && (a == left.end() || S_ISREG(a->second.native.st_mode)) &&
          (b == right.end() || S_ISREG(b->second.native.st_mode)) &&
          ignore->Matches((a != left.end() ? a : b)->second.entry.name)) {
        ++result.ignored;
        continue;
      }
      CompareEntry e;
      e.relative = name;
      if (a != left.end()) {
        e.left = a->second.entry.path;
        if (!a->second.entry.directory && a->second.entry.sizeKnown)
          e.leftBytes = a->second.entry.size;
      }
      if (b != right.end()) {
        e.right = b->second.entry.path;
        if (!b->second.entry.directory && b->second.entry.sizeKnown)
          e.rightBytes = b->second.entry.size;
      }
      const auto collision = FindCaseCollision(caseCollisions, name);
      if (collision != caseCollisions.end()) {
        e.state = CompareState::PotentialCaseCollision;
        if (result.HasPlan())
          e.plan = ComparePlan::Conflict;
        e.detail = DisplayPathBytes(std::string(collision->first), PathByteDisplay::QuotedLiteral) +
                   " and " + DisplayPathBytes(std::string(collision->second), PathByteDisplay::QuotedLiteral) +
                   " differ only in ASCII case. These names can collide on a case-insensitive filesystem.";
        if (collision->first != name)
          e.detail += " This entry is below an affected folder.";
      } else if (a == left.end() || b == right.end()) {
        const bool onlyRight = a == left.end();
        const auto parent = ExistingParent(onlyRight ? left : right, name);
        auto &present = onlyRight ? b->second : a->second;
        // A path blocked by a file or link is a type conflict, not an
        // observed absence in a folder.
        e.regularFileWithMissingPeer = result.planScope == ComparePlanScope::Local &&
            !r.projectCopies && S_ISREG(present.native.st_mode) && S_ISDIR(parent->second.native.st_mode);
        if (VisibleEntriesOnly(parent->second.listing)) {
          e.state = CompareState::Unverified;
          e.detail = "Not shown by the FTP server; absence is not verified.";
        } else
          e.state = onlyRight ? CompareState::OnlyRight : CompareState::OnlyLeft;
        const bool ftpPlan = result.planScope == ComparePlanScope::FtpToLocal;
        if (e.regularFileWithMissingPeer && previouslyPaired && previouslyPaired(result, name)) {
          e.plan = ComparePlan::Review;
          try {
            (onlyRight ? e.rightHash : e.leftHash) = Digest(present, control);
          } catch (const std::runtime_error &error) {
            // The scanned absence remains known even if the survivor cannot
            // be read. A changed revision still fails the final inventory check.
            e.detail = error.what();
          }
        } else if (result.HasPlan()) {
          if (onlyRight != result.rightToLeft) {
            if (ftpPlan && e.state == CompareState::Unverified && ftpExactLookup)
              CheckUnlistedFtpName(e, *parent, present.entry.name, onlyRight, ftpExactLookup, control);
            e.plan = e.state == CompareState::Unverified ? ComparePlan::LocalNotListed :
                     (onlyRight ? ComparePlan::KeepRight : ComparePlan::KeepLeft);
          } else if (!S_ISDIR(parent->second.native.st_mode)) {
            e.plan = ComparePlan::Conflict;
            e.detail = std::string(result.rightToLeft ? "The left-side" : "The right-side") +
                       " parent is not a folder: " + parent->first;
          } else if ((ftpPlan || gitHubPlan) && !present.entry.directory && !present.entry.link &&
                     (!r.checksum || (ftpPlan && !present.fromMlsd) || !present.entry.sizeKnown)) {
            e.plan = ComparePlan::MissingLocalFile;
            e.detail = !r.checksum ? "Compare with SHA-256 to prepare this download."
                                   : "Download requires a typed MLSD file with a known size.";
          } else if (present.local ? S_ISREG(present.native.st_mode) :
                     (!present.entry.directory && !present.entry.link && present.entry.sizeKnown)) {
            e.plan = ComparePlan::CopyFile;
            const auto slash = name.rfind('/');
            const auto immediate = slash == std::string::npos ? "" : name.substr(0, slash);
            try {
              if (ftpPlan || gitHubPlan)
                (result.rightToLeft ? e.rightHash : e.leftHash) = Digest(present, control);
              e.copyFile = std::make_shared<HeldComparedFile>(
                  present, result.rightToLeft ? right : left, result.rightToLeft ? left : right,
                  immediate, parent->first);
            } catch (const std::runtime_error &error) {
              e.plan = ComparePlan::Review;
              if (gitHubPlan) e.state = CompareState::Error;
              if (ftpPlan) ftpCandidatesChecked = false;
              e.detail = error.what();
            }
          } else if (present.entry.directory && !present.entry.link) {
            e.plan = ComparePlan::MissingFolder;
            if (result.planScope == ComparePlanScope::Local && !r.projectCopies &&
                name.find('/') == std::string::npos && !present.pruned) {
              auto &from = result.rightToLeft ? right : left;
              auto &to = result.rightToLeft ? left : right;
              const auto prefix = name + "/";
              const auto child = from.lower_bound(prefix);
              // A known child disproves emptiness. An empty visible listing does not prove it.
              if (child == from.end() || child->first.compare(0, prefix.size(), prefix) != 0) {
                try {
                  const auto source = HoldParents(from, name);
                  if (source.back()->IsEmpty()) {
                    const auto destination = HoldParents(to, "");
                    struct stat existing;
                    if (!fstatat(destination.back()->Descriptor(), name.c_str(), &existing, AT_SYMLINK_NOFOLLOW)) {
                      e.plan = ComparePlan::Conflict;
                      e.detail = "The destination name is already occupied.";
                    } else {
                      if (errno != ENOENT)
                        ManifestFiles::SystemError("Check empty-folder destination");
                      e.emptyFolder = std::make_shared<ComparedEmptyFolder>(
                          ComparedEmptyFolder{present.native, source.front(), source.back(), destination.back()});
                      e.plan = ComparePlan::CreateEmptyFolder;
                      e.detail = "Creates a new empty folder with default permissions; no source metadata is copied.";
                    }
                  }
                } catch (const std::runtime_error &error) {
                  e.detail = error.what();
                }
              }
            }
          } else {
            e.plan = ComparePlan::Review;
            e.detail = !present.entry.sizeKnown ? "File size unknown; not a copy candidate."
                                                : "Links and special files are not copy candidates.";
          }
        }
      } else {
        auto &x = a->second;
        auto &y = b->second;
        if (result.planScope == ComparePlanScope::Local && !r.projectCopies &&
            S_ISREG(x.native.st_mode) && S_ISREG(y.native.st_mode))
          e.textPair = std::make_shared<ComparedTextPair>(ComparedTextPair{x.native, y.native});
        const bool sizesDiffer = x.entry.sizeKnown && y.entry.sizeKnown && x.entry.size != y.entry.size;
        if (x.entry.directory != y.entry.directory ||
            x.entry.link != y.entry.link ||
            (x.local && y.local &&
             (x.native.st_mode & S_IFMT) != (y.native.st_mode & S_IFMT))) {
          e.state = CompareState::TypeDifferent;
          if (x.local && y.local)
            e.detail = std::string("Types: left ") + LocalEntryKind(x.native.st_mode) +
                       "; right " + LocalEntryKind(y.native.st_mode) + ".";
        } else if (x.entry.link) {
          if (x.local && y.local) {
            e.state = x.link == y.link ? CompareState::LinkMatch : CompareState::LinkTargetDifferent;
            e.detail = "Stored left link target: " + DisplayPathBytes(x.link, PathByteDisplay::QuotedLiteral) +
                       "\nStored right link target: " + DisplayPathBytes(y.link, PathByteDisplay::QuotedLiteral);
          } else {
            e.state = CompareState::Unverified;
            e.detail = "Link contents are not exposed by this provider. Links "
                       "are never followed.";
          }
        } else if (x.entry.directory)
          e.state = CompareState::DirectoryMatch;
        else if ((x.local && !S_ISREG(x.native.st_mode)) ||
                 (y.local && !S_ISREG(y.native.st_mode))) {
          e.state = CompareState::Unverified;
          e.detail = "Special files are not opened.";
        } else if (sizesDiffer &&
                   !(r.checksum && result.planScope == ComparePlanScope::Local && !r.projectCopies))
          e.state = CompareState::SizeDifferent;
        else if (!r.checksum)
          e.state = x.entry.sizeKnown && y.entry.sizeKnown
                        ? CompareState::SizeMatch
                        : CompareState::Unverified;
        else {
          try {
            auto leftHash = Digest(x, control);
            e.rightHash = Digest(y, control);
            e.leftHash = std::move(leftHash);
            e.state = e.leftHash == e.rightHash
                          ? CompareState::Verified
                          : (sizesDiffer ? CompareState::SizeDifferent : CompareState::ContentDifferent);
            if (e.state == CompareState::Verified)
              CompareVerifiedMetadata(e, x.native, y.native, result);
          } catch (const Cancelled &) {
            throw;
          } catch (const std::exception &error) {
            e.state = CompareState::Error;
            e.detail = error.what();
          }
        }
        if (result.HasPlan())
          e.plan = PlanForPair(e.state);
        if (r.projectCopies && S_ISREG(x.native.st_mode) && S_ISREG(y.native.st_mode) &&
            (e.state == CompareState::ContentDifferent || e.state == CompareState::SizeDifferent)) {
          auto &from = result.rightToLeft ? right : left;
          auto &to = result.rightToLeft ? left : right;
          const auto slash = name.rfind('/');
          const auto parent = slash == std::string::npos ? "" : name.substr(0, slash);
          try {
            e.plan = ComparePlan::CopyAlongside;
            const auto output = e.OutputRelative();
            Need(!from.count(output), "The proposed .incoming name is also a source entry.");
            struct stat existing;
            const auto target = to.at(name).entry.path + ".incoming";
            Need(lstat(target.c_str(), &existing) < 0 && errno == ENOENT,
                 "The proposed .incoming name is occupied or cannot be checked.");
            auto file = std::make_shared<HeldComparedFile>(from.at(name), from, to, parent, parent);
            file->original = std::make_unique<HeldComparedFile::OriginalPin>(to.at(name));
            file->originalTarget = to.at(name).native;
            e.copyFile = std::move(file);
          } catch (const std::runtime_error &error) {
            e.plan = ComparePlan::Review;
            e.detail = error.what();
          }
        }
      }
      if (e.state == CompareState::Verified)
        ++result.verified;
      else if (e.state == CompareState::SizeMatch)
        ++result.sizeOnly;
      else if (e.state == CompareState::Unverified ||
               e.state == CompareState::Error)
        ++result.unverified;
      else if (!CompareMatch(e.state))
        ++result.different;
      result.entries.push_back(std::move(e));
    }
    // Re-list names and identities so missing/unreadable or changing trees
    // never turn into a successful comparison of a partial scan.
    auto validateTree = [&](const Tree &tree, const std::string &path) {
      if (!ParseLocation(path).GitHub()) {
        Validate(tree, Scan(path, r.entryLimit, control, ignoreDirectories), control);
        return;
      }
      // Tree IDs cover all descendant names, subtrees and blob revisions.
      FileEntry current;
      Need(StatFile(path, current, control) && tree.at("").entry.SameRevision(current),
           "The GitHub folder changed during comparison. Run it again.");
    };
    if (leftLocation.GitHub()) {
      validateTree(right, r.right);
      validateTree(left, r.left);
    } else {
      validateTree(left, r.left);
      validateTree(right, r.right);
    }
    control.Check();
    Need(leftGuard == ArchiveGuard(r.left) &&
             rightGuard == ArchiveGuard(r.right),
         "An archive changed during comparison. Run it again.");
    finalChecksPassed = true;
    result.ftpRowsValidated = result.planScope == ComparePlanScope::FtpToLocal && r.checksum;
    const auto limitedListing = [](const Tree &tree) {
      return std::any_of(tree.begin(), tree.end(), [](const auto &row) {
        return VisibleEntriesOnly(row.second.listing);
      });
    };
    if (limitedListing(left) || limitedListing(right))
      result.error = "Only entries shown by the FTP server were compared. "
                     "Its directory listings may omit readable entries.";
    else if (result.unverified)
      result.error = "Some entries could not be verified. See the result rows.";
    result.complete = result.error.empty();
    const bool zipGhosts = result.planScope == ComparePlanScope::ZipToLocal;
    const bool gitGhosts = gitHubPlan && GitHubObservations::Current(gitSnapshot);
    // MLSD cannot prove absence on FTP. Two successful matching inventories
    // *can* prove which typed children were advertised and absent locally.
    const bool ftpGhosts = ftp && ftpCandidatesChecked && ftp->Current() &&
        std::none_of(result.entries.begin(), result.entries.end(), [](const auto &e){ return e.state == CompareState::Error; });
    if (r.collectGhosts && (ftpGhosts || (result.complete &&
        (result.planScope == ComparePlanScope::Local || zipGhosts || gitGhosts || tar)))) {
      auto ghosts = std::make_shared<CompareGhosts>();
      const auto &target = result.rightToLeft ? left : right;
      const auto &sourceTree = result.rightToLeft ? right : left;
      const auto onlySource = result.rightToLeft ? CompareState::OnlyRight : CompareState::OnlyLeft;
      for (const auto &entry : result.entries) {
        control.Check();
        if (entry.state != onlySource) continue;
        if ((zipGhosts || gitGhosts || ftpGhosts) && entry.plan != ComparePlan::CopyFile &&
            entry.plan != ComparePlan::MissingFolder && entry.plan != ComparePlan::MissingLocalFile)
          continue; // Do not turn ambiguous, special or unconfirmed members into destination labels.
        const auto slash = entry.relative.rfind('/');
        const auto relativeParent = slash == std::string::npos ? "" : entry.relative.substr(0, slash);
        const auto parent = target.find(relativeParent);
        if (parent == target.end() || !S_ISDIR(parent->second.native.st_mode)) continue;
        std::string folder = result.Destination().canonical;
        if (!relativeParent.empty()) {
          if (folder.back() != '/') folder += '/';
          folder += relativeParent;
        }
        const auto &item = sourceTree.at(entry.relative);
        if (ftpGhosts && (!item.fromMlsd || item.entry.link)) continue;
        const auto &file = item.entry;
        if (tar && (file.link || (!file.directory && !file.sizeKnown))) continue;
        auto &names = ghosts->folders.try_emplace(folder, MissingInFolder{
            parent->second.native.st_dev, parent->second.native.st_ino, {}}).first->second.names;
        names.push_back(file.name + (file.directory && !file.link ? "/" : ""));
      }
      if (!ghosts->folders.empty()) {
        if (ftpGhosts) {
          ghosts->ftp = ftp;
          ghosts->ftpCompared = time(nullptr);
        }
        if (gitGhosts) ghosts->github = gitSnapshot;
        if (zipGhosts) {
          auto zip = FindArchiveVolumes(source.archive);
          Need(zip.kind == ArchiveVolumes::Single && zip.files.size() == 1 &&
                   zip.Fingerprint() == result.zipVersion,
               "The ZIP changed before its missing entries could be displayed. Compare again.");
          ghosts->archive = std::move(zip);
        }
        if (tar) {
          tar->Verify();
          ghosts->archive = std::move(tar);
        }
        result.ghosts = std::move(ghosts);
      }
    }
  } catch (const Cancelled &) {
    result.complete = false;
    finalChecksPassed = false;
    result.cancelled = true;
    result.error = "Comparison cancelled. Results are incomplete.";
  } catch (const std::exception &e) {
    result.complete = false;
    finalChecksPassed = false;
    result.error = e.what();
  }
  if (!finalChecksPassed && !result.entries.empty()) {
    result.error += " All displayed results are provisional because final checks did not finish.";
    result.verified = result.sizeOnly = result.different = 0;
    result.unverified = result.entries.size();
    for (auto &entry : result.entries) {
      if (result.planScope == ComparePlanScope::FtpToLocal || result.planScope == ComparePlanScope::GitHubToLocal)
        entry.plan = ComparePlan::Review;
      entry.leftBytes = entry.rightBytes = -1;
      entry.leftHash.clear();
      entry.rightHash.clear();
      if (entry.state != CompareState::Error)
        entry.state = CompareState::Unverified;
      if (entry.detail.empty())
        entry.detail = "Final comparison checks did not finish successfully.";
    }
  }
  const bool inventoryValid = result.planScope == ComparePlanScope::FtpToLocal
      ? finalChecksPassed : result.complete;
  if (result.HasCopyPlan() && !inventoryValid)
    for (auto &entry : result.entries) {
      entry.plan = ComparePlan::Review;
      entry.copyFile.reset();
      entry.emptyFolder.reset();
    }
  return result;
}

bool CanInspectFirstTextDifference(const CompareResult &result, size_t index) {
  return result.complete && !result.projectCopies && result.planScope == ComparePlanScope::Local &&
         index < result.entries.size() && bool(result.entries[index].textPair);
}

namespace {
constexpr off_t kTextFileLimit = 256 * 1024;
constexpr size_t kLinePreviewBytes = 180;

std::string_view NextTextLine(std::string_view &remaining) {
  const auto newline = remaining.find('\n');
  auto line = remaining.substr(0, newline == remaining.npos ? remaining.size() : newline + 1);
  remaining.remove_prefix(line.size());
  return line;
}

std::string TextLinePreview(std::string_view line) {
  if (line.empty()) return "[end of file]";
  const bool terminated = line.back() == '\n';
  if (terminated) line.remove_suffix(1);
  const auto keep = Utf8PrefixBytes(line, kLinePreviewBytes);
  auto text = "\"" + DisplayPathBytes(std::string(line.substr(0, keep))) + "\"";
  if (keep < line.size()) text += " [line preview truncated]";
  if (!terminated) text += " [no final newline]";
  return text;
}
}

std::string InspectFirstTextDifference(const CompareResult &result, size_t index,
                                       const TransferControl &control) {
  if (!CanInspectFirstTextDifference(result, index))
    return "Select a regular file present in both folders after a complete local comparison.";
  const auto &entry = result.entries[index];
  const auto &pair = *entry.textPair;
  const auto verifyRoot = [](const ComparedFolder &root) {
    struct stat current;
    const char *error = "A compared folder changed. Run the comparison again.";
    Need(!InterruptedVolumes().ContainsResolved(root.path) && !lstat(root.path.c_str(), &current) &&
         S_ISDIR(current.st_mode) && current.st_dev == root.device && current.st_ino == root.node, error);
#ifdef __HAIKU__
    Need(current.st_crtim.tv_sec == root.created.tv_sec &&
         current.st_crtim.tv_nsec == root.created.tv_nsec, error);
#endif
  };
  const auto verifyFile = [&](const std::string &path, const struct stat &revision) {
    control.Check();
    struct stat current;
    Need(!InterruptedVolumes().ContainsResolved(path) && !lstat(path.c_str(), &current) &&
         SameLocalRevision(revision, current),
         "File changed or is unavailable: " + DisplayPathBytes(path) + ". Run the comparison again.");
  };
  try {
    verifyRoot(result.leftFolder);
    verifyRoot(result.rightFolder);
    verifyFile(entry.left, pair.leftRevision);
    verifyFile(entry.right, pair.rightRevision);
    if (pair.leftRevision.st_size > kTextFileLimit || pair.rightRevision.st_size > kTextFileLimit)
      return "Text inspection is limited to 256 KiB per file. No file contents were read.";
    const auto read = [&](const std::string &path, const struct stat &revision) {
      std::string bytes;
      ReadLocalPrefix(path, revision, static_cast<size_t>(revision.st_size),
                      [&](const char *data, size_t size) { bytes.append(data, size); }, control);
      return bytes;
    };
    const auto left = read(entry.left, pair.leftRevision);
    const auto right = read(entry.right, pair.rightRevision);
    std::string inspection;
    if (!ValidPlainUtf8(left) || !ValidPlainUtf8(right))
      inspection = "Text inspection requires plain UTF-8. Binary or other encodings are not supported.";
    else if (left == right)
      inspection = "No text difference. The file contents are identical.";
    else {
      std::string_view leftRest = left, rightRest = right, previous;
      auto leftLine = NextTextLine(leftRest), rightLine = NextTextLine(rightRest);
      size_t line = 1;
      while (leftLine == rightLine) {
        control.Check();
        previous = leftLine;
        leftLine = NextTextLine(leftRest);
        rightLine = NextTextLine(rightRest);
        ++line;
      }
      inspection = "First text difference at line " + std::to_string(line) + ".";
      if (line > 1) inspection += "\nPrevious shared line: " + TextLinePreview(previous);
      inspection += "\nLeft: " + TextLinePreview(leftLine) + "\nRight: " + TextLinePreview(rightLine);
      if (!leftRest.empty()) inspection += "\nNext on left: " + TextLinePreview(NextTextLine(leftRest));
      if (!rightRest.empty()) inspection += "\nNext on right: " + TextLinePreview(NextTextLine(rightRest));
    }
    verifyRoot(result.leftFolder);
    verifyRoot(result.rightFolder);
    verifyFile(entry.left, pair.leftRevision);
    verifyFile(entry.right, pair.rightRevision);
    return inspection;
  } catch (const Cancelled &) {
    return "Text inspection cancelled.";
  } catch (const std::exception &error) {
    return std::string("Text inspection unavailable: ") + error.what();
  }
}
} // namespace Listi
