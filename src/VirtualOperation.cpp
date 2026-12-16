// SPDX-License-Identifier: MIT
#include "ComparedCopyJob.h"
#include "GitHubEpoch.h"
#include "JobReportStore.h"
#include "DirectoryFinalization.h"
#include "RemovableCopy.h"
#include "StagingSpace.h"
#include "Sha256.h"
#include "SftpFile.h"
#include "LocalTransferSelection.h"
#include "RecoveryInventory.h"
#include "UnavailableVolume.h"
#include "VirtualFile.h"
#include <algorithm>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <cstring>
#include <exception>
#include <filesystem>
#include <fcntl.h>
#include <limits>
#include <set>
#include <sys/stat.h>
#include <unistd.h>

namespace Listi {
namespace {
struct TempFile {
  RecoveryRecord record;
  std::string folder, path;
  struct stat directory{}, file{};
  int fd = -1, parent = -1;
  TempFile(const std::string &name, const std::string &source, const std::string &target)
      : record("scratch", std::filesystem::canonical("/tmp"), "Listi-transfer-", source, target),
        folder(record.Stage()), path(ChildLocation(folder, name)) {
    if (mkdir(folder.c_str(), 0700))
      throw std::runtime_error("Cannot create private transfer staging.");
    parent = open(folder.c_str(), O_DIRECTORY | O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
    try {
      if (parent < 0 || fstat(parent, &directory))
        throw std::runtime_error("Cannot open private transfer staging.");
      record.Advance(RecoveryPhase::Writing, &directory);
      fd = openat(parent, name.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
      if (fd < 0 || fstat(fd, &file))
        throw std::runtime_error("Cannot create transfer staging file.");
    } catch (...) {
      Cleanup();
      throw;
    }
  }
  ~TempFile() { Cleanup(); }
  void Cleanup() noexcept {
    if (fd >= 0)
      close(fd);
    if (parent < 0)
      return;
    struct stat current;
    const auto leaf = std::filesystem::path(path).filename();
    if (!fstatat(parent, leaf.c_str(), &current, AT_SYMLINK_NOFOLLOW) &&
        current.st_dev == file.st_dev && current.st_ino == file.st_ino)
      unlinkat(parent, leaf.c_str(), 0);
    try {
      const auto base = ParentLocation(folder);
      if (!stat(base.c_str(), &current)) {
        PinnedDirectory namespaceParent(base, current.st_dev, current.st_ino);
        if (!lstat(folder.c_str(), &current) && current.st_dev == directory.st_dev &&
            current.st_ino == directory.st_ino &&
            !unlinkat(namespaceParent.Descriptor(), LocationLeaf(folder).c_str(), AT_REMOVEDIR)) {
          namespaceParent.FlushAfterCleanup();
          record.Retire();
        }
      }
    } catch (...) { /* Read-only review still available. */ }
    close(parent);
  }
  void Write(const char *p, size_t n) {
    while (n) {
      auto r = WriteStaging(fd, p, n);
      if (r < 0 && errno == EINTR)
        continue;
      if (r <= 0)
        throw std::runtime_error(
            std::string("Could not write private transfer staging: ") +
            strerror(r < 0 ? errno : EIO));
      p += r;
      n -= r;
    }
  }
  void Finish(const FileEntry &source) {
    // Preserve available portable metadata, never import setuid/setgid bits.
    if (fchmod(fd, source.permissions & 0777))
      throw std::runtime_error(strerror(errno));
    if (source.modifiedKnown || source.modified > 0) {
      struct timespec times[2] = {
          {0, UTIME_OMIT}, {source.modified, source.ModifiedNanoseconds()}};
      if (futimens(fd, times))
        throw std::runtime_error(strerror(errno));
    }
    if (fsync(fd))
      throw std::runtime_error(strerror(errno));
    if (close(fd)) {
      fd = -1;
      throw std::runtime_error(strerror(errno));
    }
    fd = -1;
  }
};
std::string RemoteDigest(const std::string &path, const TransferControl &control) {
  Sha256 hash;
  ReadFile(path, [&](const char *data, size_t count) {
    if (control.cleanup) {
      control.Check();
      control.cleanup->Consume(count);
    }
    hash.Update(data, count);
  }, control);
  return hash.Finish();
}
bool MatchesRemoteSelection(const FileEntry &selected, const FileEntry &current) {
  return selected.directory == current.directory && selected.link == current.link &&
         (!selected.permissionsKnown || (current.permissionsKnown && selected.permissions == current.permissions)) &&
         (!selected.sizeKnown || (current.sizeKnown && selected.size == current.size)) &&
         (!selected.modifiedKnown || selected.SameModification(current)) &&
         (selected.providerIdentity.empty() || selected.providerIdentity == current.providerIdentity);
}

// Enumeration order may change even when the source tree does not.
bool SameListing(std::vector<FileEntry> &before, std::vector<FileEntry> &after) {
  auto byName = [](const FileEntry &a, const FileEntry &b) { return a.name < b.name; };
  std::sort(before.begin(), before.end(), byName);
  std::sort(after.begin(), after.end(), byName);
  return std::equal(before.begin(), before.end(), after.begin(), after.end(),
                    [](const FileEntry &a, const FileEntry &b) {
                      return a.name == b.name && a.SameRevision(b);
                    });
}
std::string TransferIdentity(const std::string &path) {
  auto location = ParseLocation(path);
  if (location.Local() || location.Archive())
    return location.URL();
  return location.CanonicalAuthority() + EncodePath(location.path);
}
void CheckFrozenSource(const std::string &path, const NodeIdentity &expected) {
  struct stat st;
  if (lstat(path.c_str(), &st) || st.st_dev != expected.device || st.st_ino != expected.inode)
    throw std::runtime_error("Selected source changed; operation stopped.");
}
bool WithinSftpSelection(const std::string &path, const std::set<std::string> &sources) {
  if (sources.empty())
    return false;
  for (auto candidate = path;; candidate = ParentLocation(candidate)) {
    if (sources.count(TransferIdentity(candidate)))
      return true;
    if (ParseLocation(candidate).path == "/")
      return false;
  }
}

// Read-only safety checks for an SFTP transfer batch. A verified spelling and
// canonical path are namespace evidence, not a persistent SFTP v3 object ID.
using LocalDownloadPlan = std::map<std::string, std::optional<struct stat>>;

struct SftpDownloadPreflight {
  explicit SftpDownloadPreflight(const TransferControl &control) : control(control) {}

  const TransferControl &control;
  LocalTransferSelection localOutputs;
  LocalDownloadPlan plan;
  std::vector<std::pair<std::string, std::string>> remoteSources;
  size_t visited = 0;

  void Project(const std::string &source, const FileEntry &input, const std::string &target,
               bool protectRemote, unsigned depth = 0, bool parentExists = true) {
    control.Check();
    if (depth > 128 || ++visited > 200000)
      throw std::runtime_error("Folder tree exceeds the transfer limit");
    if (input.link)
      throw std::runtime_error("Links are not followed during archive/network transfers: " + source);
    if (protectRemote && (input.directory || !depth))
      remoteSources.emplace_back(input.directory ? source : ParentLocation(source),
                                 input.directory ? "" : LocationLeaf(source));

    std::optional<struct stat> output;
    if (parentExists) {
      struct stat st;
      if (!lstat(target.c_str(), &st)) {
        if ((input.directory && !S_ISDIR(st.st_mode)) ||
            (!input.directory && !S_ISREG(st.st_mode)))
          throw std::runtime_error("Cannot safely merge with the local destination: " + target);
        output = st;
      } else if (errno != ENOENT) {
        throw std::runtime_error("Cannot check destination: " + target);
      }
      if (!output || !input.directory)
        localOutputs.AddOutput(target, control);
    }
    if (!plan.emplace(target, output).second)
      throw std::runtime_error("More than one selected entry projects to: " + target);
    if (input.directory)
      for (const auto &child : ListFiles(source, control))
        Project(child.path, child, ChildLocation(target, child.name), protectRemote,
                depth + 1, bool(output));
  }

  void CheckOverlap() {
    if (localOutputs.Empty())
      return;
    std::map<std::string, std::set<std::string>> listed;
    for (const auto &[folder, leaf] : remoteSources) {
      auto [it, added] = listed.try_emplace(folder);
      if (added)
        it->second = ListSftpNames(ParseLocation(folder), control);
      if (!leaf.empty() && !it->second.count(leaf))
        throw std::runtime_error("Cannot establish exact SFTP name: " + folder);
      localOutputs.CheckSourceFolder(it->second, folder, leaf, control);
    }
    localOutputs.RecheckWitnesses(control);
  }
};

struct SftpTransferPreflight {
  explicit SftpTransferPreflight(const TransferControl &control) : control(control) {}

  const TransferControl &control;
  std::set<std::string> sourcePaths, checkedParents, outputs;
  std::map<std::string, std::set<std::string>> names;
  size_t visited = 0;
  LocalTransferSelection localSelection;
  std::map<std::string, bool> localPlan;

  const std::set<std::string> &Names(const std::string &folder) {
    auto found = names.find(folder);
    if (found == names.end())
      found = names.emplace(folder, ListSftpNames(ParseLocation(folder), control)).first;
    return found->second;
  }

  void CheckPath(const std::string &path) {
    const auto location = ParseLocation(path);
    if (CanonicalSftpPath(location, control) != location.path)
      throw std::runtime_error("Cannot establish canonical SFTP path: " + path);
    if (location.path == "/")
      return;
    const auto parent = ParentLocation(path);
    if (!Names(parent).count(LocationLeaf(path)))
      throw std::runtime_error("Cannot establish exact SFTP name: " + path);
  }

  void CheckParents(const std::string &path) {
    std::vector<std::string> pending;
    for (auto folder = path; !checkedParents.count(folder); folder = ParentLocation(folder)) {
      pending.push_back(folder);
      if (ParseLocation(folder).path == "/")
        break;
    }
    for (auto it = pending.rbegin(); it != pending.rend(); ++it) {
      FileEntry entry;
      if (!StatFile(*it, entry, control) || !entry.directory || entry.link)
        throw std::runtime_error("Cannot establish SFTP parent folder: " + *it);
      CheckPath(*it);
      checkedParents.insert(*it);
    }
  }

  void CheckOutputName(const std::string &target) {
    if (WithinSftpSelection(target, sourcePaths) || !outputs.insert(TransferIdentity(target)).second)
      throw std::runtime_error("SFTP destination overlaps a selected source or output: " + target);
  }

  void CheckOutput(const std::string &source, const FileEntry &input,
                   const std::string &target, unsigned depth = 0,
                   bool parentExists = true) {
    control.Check();
    if (depth > 128 || ++visited > 200000)
      throw std::runtime_error("Folder tree exceeds the transfer limit");
    if (input.link)
      throw std::runtime_error("Links are not followed during archive/network transfers: " + source);
    if (depth && ParseLocation(source).scheme == "sftp")
      CheckPath(source);
    CheckOutputName(target);
    FileEntry entry;
    const bool exists = parentExists && StatFile(target, entry, control);
    if (exists) {
      if (entry.link || entry.directory != input.directory)
        throw std::runtime_error("Cannot safely merge with the SFTP destination: " + target);
      CheckPath(target);
    }
    if (!localSelection.Empty()) {
      localPlan.emplace(TransferIdentity(target), exists);
      // An existing merge folder is not modified by opening it. Each actual
      // mkdir, upload and replacement checks its nearest existing parent.
      if (parentExists && (!exists || !input.directory))
        localSelection.CheckParent(Names(ParentLocation(target)), target,
                                   exists ? &entry : nullptr, control);
    }
    if (input.directory) {
      // Check projected names even for new trees, but do not query destination
      // children beneath a folder which has not been created yet.
      for (const auto &child : ListFiles(source, control))
        CheckOutput(child.path, child, ChildLocation(target, child.name), depth + 1, exists);
    }
  }
};

struct Runner {
  const Hooks &hooks;
  const Job &job;
  // Preserve each local destination directory across staging, recursive descent
  // and conflict questions. Contents may change; the directory identity may not.
  std::map<std::string, NodeIdentity> directories;
  struct RemoteDirectory {
    FileEntry revision;
    std::optional<std::map<std::string, std::string>> exactFolders;
  };
  // The job destination survives across roots. Descendant guards live only
  // while traversing that subtree. Never cache a listing without an identity.
  std::map<std::string, RemoteDirectory> remoteDirectories;
  std::string unverifiedDirectory;
  void VerifyRemoteDirectories(TransferControl control) {
    control.requireExactName = true;
    for (auto &[path, expected] : remoteDirectories) {
      FileEntry current;
      const auto location = ParseLocation(path);
      if (!StatFile(path, current, control) || !current.directory || current.link ||
          expected.revision.providerIdentity != current.providerIdentity ||
          ((job.action == Action::Copy || job.action == Action::Move) && location.scheme == "sftp" &&
           CanonicalSftpPath(location, control) != location.path)) {
        expected.exactFolders.reset();
        throw std::runtime_error("Remote destination folder changed: " + path);
      }
      if (!expected.revision.SameModification(current)) {
        expected.exactFolders.reset();
        expected.revision = current;
      }
      if (current.providerIdentity.empty() && unverifiedDirectory.empty())
        unverifiedDirectory = path;
    }
  }
  void BindRemoteParent(const std::string &parent, const TransferControl &control) {
    if (!remoteDirectories.count(parent)) {
      FileEntry folder;
      if (!StatFile(parent, folder, control) || !folder.directory || folder.link)
        throw std::runtime_error("Remote destination folder unavailable: " + parent);
      remoteDirectories.emplace(parent, RemoteDirectory{folder, {}});
    }
    VerifyRemoteDirectories(control);
  }
  std::string DirectoryLimitation(const std::string &path) const {
    return "The server provides no stable identity for " + path +
           "; folder replacement cannot be excluded.";
  }
  // Keep all source ancestors in scope until their local subtree is complete.
  std::map<std::string, FileEntry> downloadFolders;
  void VerifyDownloadAccess(const TransferControl &control) {
    for (const auto &[path, expected] : downloadFolders) {
      FileEntry now;
      if (!StatFile(path, now, control) || !now.directory || now.link ||
          now.providerIdentity != expected.providerIdentity ||
          (expected.permissionsKnown && !now.permissionsKnown) ||
          (expected.permissions & ~now.permissions & 0777))
        throw std::runtime_error("Source folder changed before setting destination permissions or publishing more entries: " + path);
    }
  }
  bool ExactRemoteFolder(const std::string &parent, const std::string &leaf, const FileEntry &target,
                         const TransferControl &control) {
    auto &guard = remoteDirectories.at(parent);
    if (guard.exactFolders) {
      const auto prior = guard.exactFolders->find(leaf);
      if (prior != guard.exactFolders->end() && !target.providerIdentity.empty() &&
          prior->second == target.providerIdentity)
        return true;
    }
    std::map<std::string, std::string> names;
    for (const auto &entry : ListFiles(parent, control))
      if (entry.directory && !entry.link)
        names.emplace(entry.name, entry.providerIdentity);
    const auto found = names.find(leaf);
    const bool exact = found != names.end() && found->second == target.providerIdentity;
    if (!guard.revision.providerIdentity.empty())
      guard.exactFolders = std::move(names);
    return exact;
  }
  // Keep claims across selected roots, unlike the scoped directory guards.
  std::map<std::string, std::string> directoryOwners;
  void ClaimDirectory(const std::string &key, const std::string &src, const std::string &dst) {
    const auto inserted = directoryOwners.emplace(key, src);
    if (!inserted.second && inserted.first->second != src)
      throw std::runtime_error("Two source folders resolve to the same destination: " + dst);
  }
  struct FileClaims {
    std::set<std::string> reserved;
    std::optional<std::set<std::string>> replaceable;
  };
  std::map<std::string, FileClaims> fileClaims;
  void CheckFileDestination(const std::string &dst, bool exists, const TransferControl &control) {
    const auto parent = ParentLocation(dst);
    const auto leaf = LocationLeaf(dst);
    auto &claims = fileClaims[parent];
    if (claims.reserved.count(leaf))
      throw std::runtime_error("Another selected file already claimed this destination: " + dst);
    if (exists) {
      // Stat may echo the spelling requested even when it resolved an alias.
      // Enumerate once, when replacement first matters. A newly created name
      // was absent at lookup; it must never become replaceable later this job.
      if (!claims.replaceable) {
        std::set<std::string> names;
        const auto location = ParseLocation(parent);
        if (location.scheme == "sftp") {
          names = ListSftpNames(location, control);
        } else if (!location.Local()) {
          for (const auto &entry : ListFiles(parent, control))
            names.insert(entry.name);
        } else {
          for (const auto &entry : std::filesystem::directory_iterator(parent)) {
            control.Check();
            names.insert(entry.path().filename().string());
          }
        }
        for (const auto &reserved : claims.reserved) {
          if (!names.erase(reserved))
            throw std::runtime_error("Cannot distinguish a previous destination name in " +
                                     parent + ". Use separate names.");
        }
        claims.replaceable = std::move(names);
      }
      if (!claims.replaceable->count(leaf))
        throw std::runtime_error("Destination aliases another name or was not listed separately: " +
                                 dst + ". Use separate names.");
    }
  }
  void ReservePublishedName(const std::string &dst) {
    auto &claims = fileClaims.at(ParentLocation(dst));
    const auto leaf = LocationLeaf(dst);
    claims.reserved.insert(leaf);
    if (claims.replaceable)
      claims.replaceable->erase(leaf);
  }
  std::string selectedSource;
  bool enteredLocalPublisher = false;
  std::set<std::string> protectedSftpSources;
  std::map<std::string, bool> localUploadPlan;
  LocalDownloadPlan localDownloadPlan;
  void Guard() {
    if (GitHubPath(selectedSource)) {
      const auto row = job.expectedRemoteSources.find(selectedSource);
      if (row != job.expectedRemoteSources.end())
        CheckGitHubRow(row->second.providerIdentity);
    }
    if (job.checkDestinationWindow)
      job.checkDestinationWindow();
    if (InterruptedVolumes().Contains(selectedSource))
      throw std::runtime_error(selectedSource + ": " + kUnavailableVolumeText);
    auto source = job.expectedSources.find(selectedSource);
    if (source != job.expectedSources.end())
      CheckFrozenSource(source->first, source->second);
    struct stat st;
    for (const auto &item : directories)
      if (stat(item.first.c_str(), &st) || !S_ISDIR(st.st_mode) ||
          st.st_dev != item.second.device || st.st_ino != item.second.inode)
        throw std::runtime_error(
            "Selected destination changed; operation stopped.");
  }
  void RememberDirectory(const std::string &path) {
    if (IsVirtual(path) || directories.count(path)) {
      Guard();
      return;
    }
    struct stat st;
    if (stat(path.c_str(), &st) || !S_ISDIR(st.st_mode))
      throw std::runtime_error("Destination folder is unavailable.");
    directories[path] = {int32_t(st.st_dev), int64_t(st.st_ino)};
    Guard();
  }
  Result result;
  void AddError(const std::string &error) {
    if (hooks.report)
      hooks.report->AddError(error);
    else
      result.errors.push_back(error);
  }
  void RecordOutcome(EntryOutcome entry) {
    if (hooks.report)
      hooks.report->WriteOutcome(entry, false, selectedSource);
    else
      result.outcomes.push_back(std::move(entry));
  }
  bool replaceAll = false, skipAll = false;
  bool selectedDirectory = false;
  size_t visited = 0;
  size_t deletedEntries = 0;
  size_t publishedEntries = 0, omissions = 0;
  std::string firstOmission;
  void NoteOmission(const std::string &error) {
    ++omissions;
    if (firstOmission.empty())
      firstOmission = error;
    AddError(error);
  }
  void NoteLimitedListing(const std::string &path) {
    NoteOmission(path + ": Only entries shown by the FTP server can be copied; folder completeness cannot be verified.");
  }
  void RecordPartialRoot(const std::string &dst, size_t publishedBefore,
                         const std::string &detail) {
    if (!selectedDirectory || publishedEntries == publishedBefore)
      return;
    ++result.partialCopies;
    if (!hooks.privateStaging)
      RecordOutcome({selectedSource, dst, "partial", detail});
  }
  SftpSessions sftpSessions;
  TransferControl Control(const std::string &p, bool bytes = true) {
    const auto version = job.expectedArchiveSets.empty() ? job.expectedArchiveSets.end()
        : job.expectedArchiveSets.find(ParseLocation(p).archive);
    return {[this] {
              Guard();
              return !hooks.proceed || hooks.proceed();
            },
            [&, p, bytes](uint64_t n) {
              if (hooks.progress)
                hooks.progress(p, bytes ? n : 0);
            }, nullptr, version == job.expectedArchiveSets.end() ? nullptr : &version->second, nullptr, &sftpSessions};
  }
  static uint64_t Stage(const std::string &src, const FileEntry &expected, TempFile &temp,
             const TransferControl &control, Sha256 *digest = nullptr) {
    uint64_t bytes = 0;
    if (expected.sizeKnown && expected.size < 0)
      throw std::runtime_error("Source reported an invalid transfer size.");
    const uint64_t limit = expected.sizeKnown
                               ? uint64_t(expected.size)
                               : std::numeric_limits<uint64_t>::max();
    auto readControl = control;
    if (ParseLocation(src).GitHub())
      readControl.gitBlob = &expected;
    ReadFile(
        src,
        [&](const char *data, size_t size) {
          if (size > limit - bytes)
            throw std::runtime_error(
                "Source exceeded its declared size; destination was not committed.");
          temp.Write(data, size);
          if (digest)
            digest->Update(data, size);
          bytes += size;
        },
        readControl);
    FileEntry after;
    // Remote metadata is not a transactional snapshot. Reject observable
    // changes; never claim this detects same-size edits on servers without
    // timestamps.
    if (!StatFile(src, after, control) || !expected.SameRevision(after) ||
        (expected.sizeKnown && bytes != uint64_t(expected.size)))
      throw std::runtime_error(
          "Source changed during transfer; destination was not committed");
    temp.Finish(expected);
    return bytes;
  }
  bool Replace(const std::string &p) {
    if (skipAll) {
      ++result.skipped;
      return false;
    }
    if (replaceAll)
      return true;
    Decision d = hooks.conflict ? hooks.conflict(p) : Decision::Skip;
    if (d == Decision::Abort)
      throw Cancelled();
    if (d == Decision::ReplaceAll)
      replaceAll = true;
    if (d == Decision::SkipAll)
      skipAll = true;
    if (d == Decision::Skip || d == Decision::SkipAll) {
      ++result.skipped;
      return false;
    }
    return true;
  }
  // Walk only projected paths which already exist. A missing directory
  // cannot contain an alias; a later arrival is checked again at publication.
  void CheckExistingOutputs(const std::string &src, const std::string &dst,
                            const TransferControl &control, size_t &count, unsigned depth = 0) {
    control.Check();
    struct stat target;
    if (lstat(dst.c_str(), &target)) {
      if (errno == ENOENT)
        return;
      throw std::runtime_error("Cannot check destination: " + dst);
    }
    hooks.checkOverwrite(dst, target);
    if (!S_ISDIR(target.st_mode))
      return;
    FileEntry from;
    if (!StatFile(src, from, control))
      throw std::runtime_error("Source is unavailable: " + src);
    if (!from.directory || from.link)
      return;
    if (depth >= 128)
      throw std::runtime_error("Folder tree exceeds the transfer limit");
    for (const auto &child : ListFiles(src, control)) {
      if (++count > 200000)
        throw std::runtime_error("Folder tree exceeds the transfer limit");
      CheckExistingOutputs(child.path, ChildLocation(dst, child.name), control, count, depth + 1);
    }
  }
  void CheckDisplayedDestination() {
    if (!job.displayedRemoteDestination)
      return;
    const bool named = job.action == Action::Rename || job.action == Action::MakeDirectory;
    const auto parent = named ? ParentLocation(job.destination) : ParseLocation(job.destination).URL();
    FileEntry shown;
    shown.providerIdentity = *job.displayedRemoteDestination;
    remoteDirectories.emplace(parent, RemoteDirectory{shown, {}});
    VerifyRemoteDirectories(Control(parent));
  }
  void PreflightSftpTransfer() {
    const bool moving = job.action == Action::Move;
    auto control = Control(job.destination, false);
    // These are read-only checks, not transfer progress.
    control.progress = {};
    SftpTransferPreflight check{control};
    const auto destination = ParseLocation(job.destination);
    check.CheckParents(destination.URL());
    const bool localUpload = !moving &&
        std::any_of(job.sources.begin(), job.sources.end(), [](const auto &source) {
          return ParseLocation(source).Local();
        }) && BindSftpPeer(destination, control).mayBeLocal;
    std::vector<FileEntry> inputs;
    inputs.reserve(job.sources.size());
    for (const auto &source : job.sources) {
      selectedSource = source;
      control = Control(source, false);
      control.progress = {};
      control.Check();
      const auto location = ParseLocation(source);
      if (LocationLeaf(source).empty())
        throw std::runtime_error("A location root cannot be transferred: " + source);
      if (location.scheme == "sftp") {
        if (location.CanonicalAuthority() != destination.CanonicalAuthority() &&
            !BindSftpPeer(location, control).IndependentOf(BindSftpPeer(destination, control)))
          throw std::runtime_error("Cannot distinguish these SFTP servers. Use the same address "
                                   "in both panes if they share storage.");
        check.CheckParents(ParentLocation(location.URL()));
      }
      FileEntry entry;
      if (!StatFile(source, entry, control) || (!moving && entry.link))
        throw std::runtime_error("Cannot establish source entry for SFTP transfer: " + source);
      const auto expected = job.expectedRemoteSources.find(source);
      if (!moving && expected != job.expectedRemoteSources.end() &&
          !MatchesRemoteSelection(expected->second, entry))
        throw std::runtime_error("Selected network entry changed before copying: " + source);
      if (location.scheme == "sftp") {
        // Rename moves the link itself, not its referent. Its parent was checked above.
        if (!entry.link)
          check.CheckPath(location.URL());
        check.sourcePaths.insert(TransferIdentity(source));
      }
      if (localUpload && location.Local())
        check.localSelection.Add(source, entry, control);
      inputs.push_back(std::move(entry));
    }
    if (WithinSftpSelection(job.destination, check.sourcePaths))
      throw std::runtime_error("A selected source contains the SFTP destination folder");
    for (size_t i = 0; i < job.sources.size(); ++i) {
      selectedSource = job.sources[i];
      control = Control(selectedSource, false);
      control.progress = {};
      const auto output = ChildLocation(job.destination, LocationLeaf(selectedSource));
      // Move submits one rename, not a recursive merge.
      if (moving)
        check.CheckOutputName(output);
      else
        check.CheckOutput(selectedSource, inputs[i], output);
    }
    check.localSelection.RecheckWitnesses(control);
    protectedSftpSources = std::move(check.sourcePaths);
    localUploadPlan = std::move(check.localPlan);
    selectedSource.clear();
  }
  void PreflightSftpDownload() {
    auto control = Control(job.destination, false);
    control.progress = {};
    std::vector<bool> localPeers;
    localPeers.reserve(job.sources.size());
    bool mayShareStorage = false;
    for (const auto &source : job.sources) {
      const auto location = ParseLocation(source);
      const bool local = location.scheme == "sftp" && BindSftpPeer(location, control).mayBeLocal;
      localPeers.push_back(local);
      mayShareStorage |= local;
    }
    if (!mayShareStorage)
      return;

    RememberDirectory(job.destination);
    SftpDownloadPreflight check{control};
    for (size_t i = 0; i < job.sources.size(); ++i) {
      selectedSource = job.sources[i];
      control = Control(selectedSource, false);
      control.progress = {};
      FileEntry input;
      if (LocationLeaf(selectedSource).empty() || !StatFile(selectedSource, input, control))
        throw std::runtime_error("Cannot establish source entry for SFTP download: " + selectedSource);
      const auto expected = job.expectedRemoteSources.find(selectedSource);
      if (expected != job.expectedRemoteSources.end() && !MatchesRemoteSelection(expected->second, input))
        throw std::runtime_error("Selected network entry changed before copying: " + selectedSource);
      check.Project(selectedSource, input, ChildLocation(job.destination, LocationLeaf(selectedSource)),
                    localPeers[i]);
    }
    selectedSource.clear();
    control = Control(job.destination, false);
    control.progress = {};
    check.CheckOverlap();
    localDownloadPlan = std::move(check.plan);
  }

  void CheckLocalDownloadPlan(const std::string &target, bool exists) {
    if (localDownloadPlan.empty())
      return;
    const auto found = localDownloadPlan.find(target);
    if (found != localDownloadPlan.end() && bool(found->second) == exists) {
      if (!exists)
        return;
      const auto &expected = *found->second;
      struct stat now;
      if (!lstat(target.c_str(), &now) &&
          ((S_ISDIR(expected.st_mode) && S_ISDIR(now.st_mode) &&
            expected.st_dev == now.st_dev && expected.st_ino == now.st_ino) ||
           (S_ISREG(expected.st_mode) && SameLocalRevision(expected, now))))
        return;
    }
    throw std::runtime_error("SFTP download plan changed. Refresh and try again: " + target);
  }

  void CopyFtpFile(const std::string &src, const std::string &requested) {
    const auto choice = hooks.chooseFtpUploadName(requested);
    if (choice == Decision::Abort) throw Cancelled();
    if (choice == Decision::Skip) {
      ++result.skipped;
      RecordOutcome({src, "", "skipped", "FTP upload skipped before writing."});
      return;
    }
    if (choice != Decision::FtpServerName)
      throw std::runtime_error("Choose an FTP upload name for this file. Nothing was written.");
    auto control = Control(src);
    const auto target = ParseLocation(requested);
    BindRemoteParent(ParentLocation(requested), control);
    FileEntry source;
    if (!StatFile(src, source, control) || source.directory || source.link)
      throw std::runtime_error("FTP uploads require regular local files.");
    if (hooks.fileSize) hooks.fileSize(src, source.size);
    if (hooks.progress) hooks.progress(src, 0);
    TempFile temp(LocationLeaf(requested), src, requested);
    Sha256 staged;
    const auto bytes = Stage(src, source, temp, Control(src, false), &staged);
    const auto digest = staged.Finish();
    EntryOutcome entry{src, "", "upload not confirmed", "", UploadVerification{}};
    auto &receipt = *entry.upload;
    std::string assigned;
    bool submitted = false;
    auto verify = [&](const std::string &path) {
      FileEntry before, after;
      if (!StatFile(path, before, control) || before.directory || before.link ||
          (before.sizeKnown && (before.size < 0 || uint64_t(before.size) != bytes)))
        throw std::runtime_error("FTP file is missing or has a different size: " + path);
      uint64_t received = 0;
      Sha256 actual;
      ReadFile(path, [&](const char *data, size_t n) {
        if (n > bytes - received) throw std::runtime_error("FTP file exceeds the source size.");
        received += n;
        actual.Update(data, n);
      }, Control(src, false));
      if (received != bytes || actual.Finish() != digest || !StatFile(path, after, control) ||
          !before.SameRevision(after))
        throw std::runtime_error("FTP file contents or revision failed verification: " + path);
      receipt.destinationSizeChecked = before.sizeKnown;
    };
    try {
      VerifyRemoteDirectories(control);
      UploadFtpUnique(temp.path, target, control, assigned, submitted);
      receipt.bytesWritten = bytes;
      verify(assigned);
      VerifyRemoteDirectories(control);
      entry.destination = assigned;
      entry.status = "completed";
      entry.detail = "Verified FTP upload: " + std::to_string(bytes) + " bytes; SHA-256 " + digest;
      entry.deliveredSha256 = digest;
      receipt.contentVerified = true;
      receipt.publication = Publication::Published;
    } catch (...) {
      auto failure = std::current_exception();
      if (submitted) {
        receipt.publication = Publication::Unknown;
        if (!assigned.empty()) receipt.recoveryPaths.push_back(assigned);
        entry.detail = assigned.empty()
            ? "The server may have created an unnamed file. Inspect the destination folder before retrying."
            : "An unconfirmed file may remain at " + assigned + ".";
        AddError(entry.detail + " Local source retained.");
      }
      RecordOutcome(std::move(entry));
      std::rethrow_exception(failure);
    }
    ++publishedEntries;
    if (hooks.fileDone) hooks.fileDone(src, entry.destination);
    RecordOutcome(std::move(entry));
  }
  void Copy(const std::string &src, std::string dst, int depth = 0,
            const FileEntry *discovered = nullptr) {
    if (depth > 128 || ++visited > 200000)
      throw std::runtime_error("Folder tree exceeds the transfer limit");
    if (WithinSftpSelection(dst, protectedSftpSources))
      throw std::runtime_error("SFTP destination overlaps a selected source: " + dst);
    if (InterruptedVolumes().Contains(src))
      throw std::runtime_error(src + ": " + kUnavailableVolumeText);
    const auto parent = ParentLocation(dst);
    struct DirectoryScope {
      std::map<std::string, NodeIdentity> &entries;
      std::string parent, destination;
      bool hadParent, hadDestination;
      ~DirectoryScope() {
        if (!hadDestination)
          entries.erase(destination);
        if (!hadParent)
          entries.erase(parent);
      }
    } scope{directories, parent, dst, directories.count(parent) != 0,
            directories.count(dst) != 0};
    auto control = Control(src);
    control.Check();
    // During recursion the destination parent is already bound. Recheck at
    // the conflict or mutation, rather than listing its ancestors twice with
    // only read-only preparation in between.
    const auto parentLocation = ParseLocation(parent);
    const bool boundSftpParent = depth > 0 && parentLocation.scheme == "sftp" &&
                                 remoteDirectories.at(parent).revision.providerIdentity.empty();
    if (!parentLocation.Local()) {
      if (!boundSftpParent)
        BindRemoteParent(parent, control);
    } else {
      RememberDirectory(parent);
    }
    struct RemoteScope {
      decltype(remoteDirectories) &guards;
      const std::string &path;
      ~RemoteScope() { guards.erase(path); }
    } remoteScope{remoteDirectories, dst};
    FileEntry source, target;
    if (!StatFile(src, source, control, discovered))
      throw std::runtime_error("Source no longer exists");
    const bool gitDownload = ParseLocation(src).GitHub();
    if (gitDownload && (source.directory || source.link || !job.expectedRemoteSources.count(src) ||
        job.expectedRemoteSources.at(src).providerIdentity.empty()))
      throw std::runtime_error("Select one ordinary file in the GitHub panel, then copy it to a local folder.");
    if (depth == 0) {
      const auto selected = job.expectedRemoteSources.find(src);
      if (selected != job.expectedRemoteSources.end() && !MatchesRemoteSelection(selected->second, source))
        throw std::runtime_error("Selected network entry changed before copying: " + src);
    }
    if (hooks.fileSize && !source.directory && !source.link &&
        source.sizeKnown && source.size >= 0)
      hooks.fileSize(src, source.size);
    if (hooks.progress)
      hooks.progress(src, 0);
    if (source.link)
      throw std::runtime_error(
          "Links are not followed during archive/network transfers");
    bool exists = StatFile(dst, target, control);
    if (gitDownload && exists)
      throw std::runtime_error(dst + ": destination already exists; not replaced.");
    CheckLocalDownloadPlan(dst, exists);
    if (!localUploadPlan.empty()) {
      const auto planned = localUploadPlan.find(TransferIdentity(dst));
      if (planned == localUploadPlan.end() || planned->second != exists)
        throw std::runtime_error("SFTP upload plan changed. Refresh and try again: " + dst);
    }
    if (exists && target.link)
      throw std::runtime_error(
          "Destination is a link; choose a real folder or file");
    if (source.directory) {
      if (depth == 0)
        selectedDirectory = true;
      if (exists && !target.directory)
        throw std::runtime_error("Destination is not a folder");
      std::vector<std::string> omitted;
      ListingMethod initialMethod;
      auto entries = ListFiles(src, control, &omitted, &initialMethod);
      // Track completeness for this subtree independently of earlier siblings.
      const size_t omittedBefore = omissions;
      if (VisibleEntriesOnly(initialMethod))
        NoteLimitedListing(src);
      for (const auto &path : omitted) {
        NoteOmission(path + ": " + kUnavailableVolumeText);
        if (!hooks.privateStaging)
          RecordOutcome({path, ChildLocation(dst, LocationLeaf(path)),
                         "unprocessed", kUnavailableVolumeText});
      }
      // The folder itself is visible even if FTP lists zero children.
      // Preserve it, but never label its contents completely copied.
      if (entries.empty() && !omitted.empty())
        return;
      std::optional<PinnedDirectory> localParent, directory;
      if (!IsVirtual(dst)) {
        const auto &identity = directories.at(parent);
        localParent.emplace(parent, identity.device, identity.inode, true);
      }
      struct SourceScope {
        decltype(downloadFolders) &folders;
        const std::string &path;
        ~SourceScope() { folders.erase(path); }
      } sourceScope{downloadFolders, src};
      if (localParent && IsVirtual(src) && !ParseLocation(src).Archive()) {
        downloadFolders.emplace(src, source);
        VerifyDownloadAccess(control);
      }
      if (localParent) {
        localParent->Verify();
        const auto leaf = LocationLeaf(dst);
        if (exists) {
          localParent->RequireExactLeaf(leaf);
        } else {
          if (mkdirat(localParent->Descriptor(), leaf.c_str(), 0700))
            throw std::runtime_error(dst + ": " + strerror(errno));
          ++publishedEntries;
        }
        struct stat named;
        if (fstatat(localParent->Descriptor(), leaf.c_str(), &named,
                    AT_SYMLINK_NOFOLLOW) || !S_ISDIR(named.st_mode))
          throw std::runtime_error(dst + ": destination directory changed.");
        if (exists && hooks.checkOverwrite)
          hooks.checkOverwrite(dst, named);
        // Do not populate a private source into a more accessible folder,
        // even on a retry or a filesystem that ignored the creation mode.
        if ((named.st_mode & 0077 & ~source.permissions) != 0)
          throw std::runtime_error(dst + ": destination folder grants access not present on the source. "
                                  "Nothing was added here. Choose a separate destination.");
        ClaimDirectory("local:" + std::to_string(named.st_dev) + ":" +
                       std::to_string(named.st_ino), src, dst);
        directories.emplace(dst, NodeIdentity{int32_t(named.st_dev), int64_t(named.st_ino)});
        Guard();
        directory.emplace(dst, named.st_dev, named.st_ino);
        if (!hooks.privateStaging && !ParseLocation(src).Archive()) {
          std::string note = exists ? "Already present on this attempt; existing permissions retained." :
                                      "This job created this folder with restricted access.";
          if (exists && (named.st_mode & 0777) != (source.permissions & 0777)) {
            result.copyLimitations = true;
            note += " Different source permissions were not applied.";
          }
          RecordOutcome({src, dst, exists ? "existing folder" : "folder created", std::move(note)});
        }
      } else {
        if (!exists) {
          VerifyRemoteDirectories(control);
          MakeFolder(dst, control);
          ++publishedEntries;
          if (!StatFile(dst, target, control) || !target.directory || target.link)
            throw std::runtime_error("Created folder could not be verified: " + dst);
        }
        // A provider can resolve an alias to the existing folder yet return
        // the requested spelling from stat. Even a stable ID cannot prove
        // that the user intended this spelling on a subsequent job.
        // SFTP verifies the literal spelling of every bound folder below;
        // it supplies no provider IDs to cache from a full directory listing.
        const bool sftpSpellingGuard = ParseLocation(dst).scheme == "sftp" &&
                                       target.providerIdentity.empty();
        if (exists && !sftpSpellingGuard && !ExactRemoteFolder(parent, LocationLeaf(dst), target, control))
          throw std::runtime_error("Cannot establish destination folder identity: " + dst);
        remoteDirectories.emplace(dst, RemoteDirectory{target, {}});
        VerifyRemoteDirectories(control);
        auto key = target.providerIdentity.empty() ? TransferIdentity(dst) :
            ParseLocation(dst).CanonicalAuthority() + "#directory:" + target.providerIdentity;
        ClaimDirectory(key, src, dst);
      }
      int skippedBefore = result.skipped;
      for (const auto &e : entries)
        Copy(e.path, ChildLocation(dst, e.name), depth + 1, &e);
      control.Check();
      std::vector<std::string> nowOmitted;
      ListingMethod finalMethod;
      auto current = ListFiles(src, control, &nowOmitted, &finalMethod);
      if (!VisibleEntriesOnly(initialMethod) && VisibleEntriesOnly(finalMethod))
        NoteLimitedListing(src);
      std::sort(omitted.begin(), omitted.end());
      std::sort(nowOmitted.begin(), nowOmitted.end());
      if (omitted != nowOmitted || !SameListing(entries, current))
        throw std::runtime_error("Source folder changed during transfer: " + src);
      const bool ordinaryCopy = job.action == Action::Copy &&
          !job.copyForArchiveMove && !hooks.privateStaging;
      std::string limitations;
      VerifyDownloadAccess(control);
      if (!exists && !IsVirtual(dst)) {
        if (source.permissions & 0077) {
          // A private staging folder must not be opened using stale access
          // bits if the source became private while a child was transferred.
          FileEntry finalSource;
          if (!StatFile(src, finalSource, control) || !source.SameRevision(finalSource) ||
              (source.permissions & 0777) != (finalSource.permissions & 0777))
            throw std::runtime_error("Source folder changed before setting destination permissions: " + src);
        }
        if (!directory->SetCopyMode(source.permissions & 0777, ordinaryCopy))
          limitations = kNtfsPermissionNotice;
        if (source.modifiedKnown || source.modified > 0) {
          struct timespec times[2] = {
              {0, UTIME_OMIT}, {source.modified, source.ModifiedNanoseconds()}};
          if (futimens(directory->Descriptor(), times))
            throw std::runtime_error(strerror(errno));
        }
      }
      if (directory && !FinalizeDirectory(*directory, *localParent,
                                          [&] { control.Check(); }, ordinaryCopy)) {
        if (!limitations.empty())
          limitations += " ";
        limitations += kNtfsDurabilityNotice;
      }
      if (!limitations.empty()) {
        result.copyLimitations = true;
        RecordOutcome({src, dst, "filesystem limitations", std::move(limitations)});
      }
      VerifyRemoteDirectories(control);
      if (result.skipped == skippedBefore && omissions == omittedBefore) {
        if (IsVirtual(dst) && !unverifiedDirectory.empty() && depth == 0) {
          result.copyLimitations = true;
          RecordOutcome({src, dst, "filesystem limitations",
                         "Entries were delivered by path. " + DirectoryLimitation(unverifiedDirectory)});
        }
        if (hooks.fileDone)
          hooks.fileDone(src, dst);
      }
      return;
    }
    if (exists && target.directory)
      throw std::runtime_error("Destination is a folder");
    CheckFileDestination(dst, exists, control);
    if (!IsVirtual(dst)) {
      struct stat before {};
      if (exists && lstat(dst.c_str(), &before))
        throw std::runtime_error("Destination changed before staging.");
      // The first conflict still goes through the normal local publisher.
      // Subsequent ordinary files need no scratch space for an already
      // chosen Skip All. Never bypass name claims or protected inputs.
      if (exists && skipAll && IsVirtual(src) && S_ISREG(before.st_mode)) {
        control.Check();
        if (hooks.checkOverwrite)
          hooks.checkOverwrite(dst, before);
        ++result.skipped;
        if (!hooks.privateStaging)
          RecordOutcome({src, dst, "skipped", ""});
        return;
      }
      TempFile temp(LocationLeaf(dst), src, dst);
      Stage(src, source, temp, control);
      control.Check();
      struct stat after {};
      const bool nowExists = lstat(dst.c_str(), &after) == 0;
      if ((!nowExists && errno != ENOENT) || nowExists != exists ||
          (exists && !SameLocalRevision(before, after)))
        throw std::runtime_error(
            "Destination changed during transfer; it was left untouched");
      Hooks local = hooks;
      local.report.reset(); // This internal result drives publication error handling.
      local.proceed = control.proceed;
      local.fileDone = {};
      local.fileFailed = {};
      local.fileSize = {};
      // The temporary source is private, but the destination is public
      // unless the containing job is itself staging an archive operation.
      local.copyConflict = {};
      // Local Run has its own cancellation type. Let its proceed callback
      // drive cancellation and translate our conflict abort at the boundary.
      local.progress = [](const std::string &, uint64_t) {};
      local.conflict = [&](const std::string &p) {
        try {
          return Replace(p) ? Decision::Replace : Decision::Skip;
        } catch (const Cancelled &) {
          return Decision::Abort;
        }
      };
      Job publish{Action::Copy, {temp.path}, ParentLocation(dst)};
      // Conflict questions and the final rename happen inside the local publisher.
      if (control.archiveVersion)
        publish.expectedArchiveSets.emplace(ParseLocation(src).archive, *control.archiveVersion);
      publish.expectedDestination = directories.at(publish.destination);
      publish.copyForArchiveMove = job.copyForArchiveMove;
      publish.adapterStage = true;
      if (!downloadFolders.empty()) {
        publish.checkDestinationWindow = [&] { VerifyDownloadAccess(control); };
        VerifyDownloadAccess(control);
      }
      Result done;
      enteredLocalPublisher = true;
      if (gitDownload) {
        struct stat staged;
        if (lstat(temp.path.c_str(), &staged) || staged.st_dev != temp.file.st_dev ||
            staged.st_ino != temp.file.st_ino || staged.st_size != source.size)
          throw std::runtime_error("Cannot verify the staged GitHub blob.");
        publish.checkDestinationWindow = [&] { CheckGitHubRow(source.providerIdentity); Guard(); };
        done = RunComparedCopy(publish, local, staged);
      } else
        done = Run(publish, local);
      result.copyLimitations |= done.copyLimitations;
      for (const auto &entry : done.outcomes)
        if (entry.status == "copied" || entry.status == "partial" ||
            entry.status == "published-flush-failed" ||
            entry.status == "published-recovery-pending") {
          ReservePublishedName(dst);
          ++publishedEntries;
        }
      // Replace already counted skipped conflicts. Completion is counted by
      // RunVirtual once per selected root, not once per published child.
      // A containing archive job must not report its private staging paths.
      if (!hooks.privateStaging) {
        for (auto &entry : done.outcomes) {
          entry.source = src;
          entry.destination = dst;
          RecordOutcome(std::move(entry));
        }
      }
      if (!done.interruptedCopyFolder.empty())
        throw RemovableCopyInterrupted(done.errors.empty() ?
            "Removable destination flush interrupted." : done.errors.front(),
            done.interruptedCopyFolder);
      if (done.cancelled)
        throw Cancelled();
      if (!done.errors.empty())
        throw std::runtime_error(done.errors.front());
      if (done.completed) {
        if (hooks.fileDone)
          hooks.fileDone(src, dst);
      }
      return;
    }
    if (ParseLocation(dst).Archive())
      throw std::runtime_error(
          "This direct transfer cannot update an archive. Copy entries to a "
          "regular folder to edit them.");
    if (exists) {
      if (!Replace(dst)) {
        if (!hooks.privateStaging)
          RecordOutcome({src, dst, "skipped", ""});
        return;
      }
      // None of our network adapters can replace the confirmed revision in
      // one server operation. Moving it aside first can strand the original.
      const std::string reason = "Cannot safely replace an existing network file. "
                                 "Choose an unused destination name: " + dst;
      if (!hooks.privateStaging)
        RecordOutcome({src, dst, "unprocessed", reason});
      throw std::runtime_error(reason);
    }
    TempFile temp(LocationLeaf(dst), src, dst);
    Sha256 expected;
    const auto stagedBytes = Stage(src, source, temp, Control(src, false), &expected);
    EntryOutcome entry{src, dst, "upload not published", "", UploadVerification{}};
    try {
      PublishUpload(src, dst, temp, expected, stagedBytes,
                    control, entry);
    } catch (...) {
      RecordOutcome(std::move(entry));
      throw;
    }
    RecordOutcome(std::move(entry));
  }
  void PublishUpload(const std::string &src, const std::string &dst,
                     const TempFile &temp,
                     Sha256 &expected, uint64_t stagedBytes,
                     const TransferControl &control, EntryOutcome &entry) {
    auto &receipt = *entry.upload;
    RecoveryRecord recovery("upload", ParentLocation(dst), ".listi-", src, dst);
    const auto &staged = recovery.Stage();
    const auto expectedDigest = expected.Finish();
    FileEntry stagedRevision;
    bool stagedExists = false, committed = false, commitAttempted = false;
    try {
      FileEntry check;
      if (StatFile(staged, check, control))
        throw std::runtime_error("Temporary transfer name collision");
      recovery.Advance(RecoveryPhase::Writing);
      VerifyRemoteDirectories(control);
      stagedExists = true;
      UploadFile(temp.path, staged, control);
      receipt.bytesWritten = stagedBytes;
      control.Check();
      if (!StatFile(staged, stagedRevision, control) || stagedRevision.directory || stagedRevision.link ||
          (stagedRevision.sizeKnown && (stagedRevision.size < 0 ||
                                        uint64_t(stagedRevision.size) != stagedBytes)))
        throw std::runtime_error(
            "Uploaded file is missing or incomplete; destination was not replaced");
      receipt.destinationSizeChecked = stagedRevision.sizeKnown;
      uint64_t received = 0;
      Sha256 actual;
      ReadFile(staged, [&](const char *data, size_t n) {
        if (n > stagedBytes - received)
          throw std::runtime_error("Uploaded file is larger than the source");
        actual.Update(data, n);
        received += n;
      }, Control(src, false));
      if (received != stagedBytes || actual.Finish() != expectedDigest)
        throw std::runtime_error(
            "Uploaded content differs from the source; destination was not replaced.");
      if (!StatFile(staged, check, control) || !stagedRevision.SameRevision(check))
        throw std::runtime_error(
            "Staged upload changed during verification; destination was not replaced.");
      receipt.contentVerified = true;
      recovery.Advance(RecoveryPhase::Ready);
      if (StatFile(dst, check, control))
        throw std::runtime_error("Destination appeared during transfer; it was left untouched: " + dst);
      recovery.Advance(RecoveryPhase::Publishing);
      control.Check();
      // Reserve before the server mutation: a lost acknowledgement still
      // leaves a possible delivery that a later root must not overwrite.
      VerifyRemoteDirectories(control);
      ReservePublishedName(dst);
      commitAttempted = true;
      receipt.publication = Publication::Unknown;
      RenameFile(staged, dst, control);
      stagedExists = false;
      committed = true;
      ++publishedEntries;
      receipt.publication = Publication::Published;
      recovery.Advance(RecoveryPhase::Published);
      entry.status = "completed";
      entry.detail = "Upload content verified.";
      for (const auto &[path, folder] : remoteDirectories)
        if (folder.revision.providerIdentity.empty()) {
          result.copyLimitations = true;
          entry.detail += " Delivered by path. " + DirectoryLimitation(path);
          break;
        }
      VerifyRemoteDirectories(control);
      recovery.Retire();
      if (hooks.fileDone)
        hooks.fileDone(src, dst);
    } catch (...) {
      auto failure = std::current_exception();
      try {
        std::rethrow_exception(failure);
      } catch (const Cancelled &) {
        result.cancelled = true;
      } catch (...) {
      }
      NetworkCleanupBudget budget;
      TransferControl cleanup{[&] {
        if (hooks.proceed && !hooks.proceed())
          result.cancelled = true;
        return !result.cancelled;
      }, {}, &budget, nullptr, nullptr, &sftpSessions};
      // No network work after explicit cancellation. SMB's synchronous library
      // and session lock have no total deadline; defer its recovery on error.
      const auto provider = ParseLocation(dst);
      const bool reconcile = !result.cancelled && provider.scheme != "smb";
      auto matches = [&](const std::string &path, const FileEntry &file,
                         const std::string &digest) {
        return !file.directory && !file.link && file.sizeKnown && file.size >= 0 &&
               uint64_t(file.size) <= budget.remaining &&
               RemoteDigest(path, cleanup) == digest;
      };
      if (reconcile && stagedExists)
        try {
          FileEntry remote;
          if (!StatFile(staged, remote, cleanup)) {
            stagedExists = false;
          } else if (receipt.contentVerified && stagedRevision.SameRevision(remote) &&
                   matches(staged, remote, expectedDigest)) {
            VerifyRemoteDirectories(cleanup);
            RemoveFile(staged, false, cleanup);
            stagedExists = StatFile(staged, remote, cleanup);
          }
        } catch (const Cancelled &) {
          result.cancelled = true;
        } catch (...) {
        }
      if (committed)
        entry.status = "published; cleanup incomplete";
      else if (commitAttempted)
        entry.status = "outcome unknown";
      if (stagedExists)
        receipt.recoveryPaths.push_back(staged);
      if (stagedExists || (commitAttempted && !committed)) {
        std::string message = committed ? "New file committed; cleanup failed. "
                                        : "Transfer interrupted. ";
        if (commitAttempted && !committed)
          message += "Publication was not acknowledged. Check " + dst + ". ";
        if (stagedExists)
          message += "Temporary transfer may remain at " + staged + ". ";
        try {
          std::rethrow_exception(failure);
        } catch (const Cancelled &) {
          message += "Operation was cancelled.";
        } catch (const std::exception &e) {
          message += e.what();
        }
        recovery.NoteFailure(result.cancelled);
        throw std::runtime_error(message);
      }
      recovery.Retire();
      std::rethrow_exception(failure);
    }
  }
  FileEntry PrepareMove(const std::string &source, const std::string &dst,
                        const TransferControl &control) {
    auto from = ParseLocation(source), to = ParseLocation(dst);
    if (from.Archive() || from.Local() ||
        from.CanonicalAuthority() != to.CanonicalAuthority())
      throw std::runtime_error(
          "Use Copy for transfers between local, archive and network "
          "locations. The source is retained.");
    BindRemoteParent(ParentLocation(dst), control);
    FileEntry target;
    if (StatFile(dst, target, control))
      throw std::runtime_error(
          "Rename/move target already exists; it was not replaced");
    const auto canonicalSource = TransferIdentity(source);
    const auto canonicalDestination = TransferIdentity(dst);
    if (canonicalDestination == canonicalSource ||
        canonicalDestination.compare(0, canonicalSource.size() + 1,
                                     canonicalSource + "/") == 0)
      throw std::runtime_error("Cannot move a folder into itself");
    const auto selected = job.expectedRemoteSources.find(source);
    if (selected == job.expectedRemoteSources.end())
      throw std::runtime_error("No confirmed network entry. Refresh and select it again.");
    FileEntry current;
    if (!StatFile(source, current, control) || !MatchesRemoteSelection(selected->second, current))
      throw std::runtime_error("Selected network entry changed or disappeared: " + source);
    return current;
  }
  std::set<std::string> unconfirmedMoves;
  void MoveNetworkEntry(const std::string &source, const std::string &dst,
                        const FileEntry &selected, TransferControl control) {
    const auto key = TransferIdentity(source);
    if (unconfirmedMoves.count(key))
      throw std::runtime_error("Previous move unconfirmed; no further move requested for " + source);
    bool submitted = false;
    control.mutationSubmitted = &submitted;
    VerifyRemoteDirectories(control);
    std::string detail;
    try {
      RenameFile(source, dst, control);
    } catch (const std::exception &error) {
      if (!submitted)
        throw;
      control.mutationSubmitted = nullptr;
      FileEntry original, target;
      bool moved = false, retained = false;
      try {
        VerifyRemoteDirectories(control);
        const bool sourcePresent = StatFile(source, original, control);
        const bool targetPresent = StatFile(dst, target, control);
        VerifyRemoteDirectories(control);
        if (!selected.providerIdentity.empty()) {
          moved = !sourcePresent && targetPresent && selected.SameRevision(target);
          retained = sourcePresent && !targetPresent && selected.SameRevision(original);
        }
      } catch (const Cancelled &) {
        result.cancelled = true;
      } catch (const std::exception &) {
        // An incomplete pair of observations cannot establish either outcome.
      }
      if (!moved) {
        std::string reason = retained ? "The same entry remains at the source." :
            "Move unconfirmed. Inspect both paths before selecting again.";
        if (!retained)
          unconfirmedMoves.insert(key);
        RecordOutcome({source, dst, retained ? "not moved" : "move unconfirmed", reason});
        if (result.cancelled)
          throw Cancelled();
        throw std::runtime_error(reason + " " + error.what());
      }
      detail = "Reply lost; fresh lookups confirmed the selected entry at the destination only.";
    }
    try {
      VerifyRemoteDirectories(control);
    } catch (const std::exception &error) {
      unconfirmedMoves.insert(key);
      const std::string reason =
          "Server reported the rename, but the destination folder could not be verified. Inspect both paths.";
      RecordOutcome({source, dst, "move destination unconfirmed", reason});
      if (dynamic_cast<const Cancelled *>(&error))
        throw;
      throw std::runtime_error(reason + " " + error.what());
    }
    if (!unverifiedDirectory.empty()) {
      result.copyLimitations = true;
      detail += (detail.empty() ? "" : " ") + DirectoryLimitation(unverifiedDirectory);
    }
    RecordOutcome({source, dst, "moved", detail});
    result.completedRoots.emplace_back(source, dst);
    if (hooks.fileDone)
      hooks.fileDone(source, dst);
  }
  struct DeleteFolder {
    const std::string &path;
    const FileEntry &entry;
    const DeleteFolder *parent;
  };
  void VerifyDeleteFolders(const DeleteFolder *folder, const TransferControl &control) {
    for (; folder; folder = folder->parent) {
      FileEntry current;
      if (!StatFile(folder->path, current, control) || !current.directory || current.link ||
          current.providerIdentity != folder->entry.providerIdentity)
        throw std::runtime_error("Folder changed during deletion: " + folder->path);
      // Child removals can legitimately change directory size and timestamps.
    }
  }
  void RecordDeletion(const std::string &path, const char *status, std::string detail,
                      const std::string &unverifiedDirectory) {
    if (!unverifiedDirectory.empty())
      detail += " " + DirectoryLimitation(unverifiedDirectory);
    RecordOutcome({path, "", status, std::move(detail)});
  }
  void DeleteTree(const std::string &p, const FileEntry &expected,
                  std::string &rootLimitation, int depth = 0,
                  const DeleteFolder *parent = nullptr) {
    if (depth > 128 || ++visited > 200000)
      throw std::runtime_error("Folder tree exceeds deletion limit");
    auto c = Control(p);
    c.requireExactName = true;
    c.Check();
    FileEntry e;
    if (!StatFile(p, e, c))
      throw std::runtime_error("Entry no longer exists");
    if (!MatchesRemoteSelection(expected, e))
      throw std::runtime_error("Entry changed before deletion: " + p);
    const bool directory = expected.directory && !expected.link;
    const DeleteFolder folder{p, e, parent};
    const DeleteFolder *chain = directory ? &folder : parent;
    if (directory) {
      const auto children = ListFiles(p, c);
      VerifyDeleteFolders(chain, c);
      for (size_t i = 0; i < children.size(); ++i) {
        try {
          DeleteTree(children[i].path, children[i], rootLimitation, depth + 1, chain);
        } catch (...) {
          for (++i; i < children.size(); ++i)
            RecordOutcome({children[i].path, "", "unprocessed", "No removal requested."});
          throw;
        }
      }
    }
    VerifyDeleteFolders(chain, c);
    // Only the selected root summarizes limitations across sibling branches.
    auto receipt = [&](const char *status, const char *detail) {
      for (auto dir = chain; dir; dir = dir->parent) {
        if (dir->entry.providerIdentity.empty()) {
          if (rootLimitation.empty())
            rootLimitation = dir->path;
          RecordDeletion(p, status, detail, dir->path);
          return;
        }
      }
      RecordDeletion(p, status, detail, parent ? "" : rootLimitation);
    };
    bool submitted = false;
    c.mutationSubmitted = &submitted;
    try {
      RemoveFile(p, directory, c);
    } catch (...) {
      // Do not resend a destructive request. A fresh read may establish
      // absence; a replacement or unreadable path proves no such thing.
      auto failure = std::current_exception();
      if (!submitted)
        std::rethrow_exception(failure);
      c.mutationSubmitted = nullptr;
      FileEntry now;
      bool consulted = false, present = true;
      try {
        present = StatFile(p, now, c);
        VerifyDeleteFolders(parent, c);
        consulted = true;
      } catch (...) {}
      if (consulted && !present) {
        ++deletedEntries;
        receipt("deleted", "Removal was not acknowledged; a fresh lookup confirmed absence at this path.");
      } else if (consulted && !e.providerIdentity.empty() &&
                 e.SameRevision(now)) {
        receipt("not deleted", "The same entry is still present.");
      } else {
        ++result.unconfirmedDeletions;
        receipt("deletion unconfirmed",
                "Removal was requested but not acknowledged. Inspect this path before selecting it again.");
      }
      std::rethrow_exception(failure);
    }
    ++deletedEntries;
    receipt("deleted",
            "Server acknowledged removal by path; replacement after the last lookup cannot be excluded.");
  }
};
} // namespace
Result RunComparedDownload(const Job &job, const Hooks &hooks, const FileEntry &expected,
                           const std::string &digest, const TransferControl &control,
                           const DownloadPublisher &publishGitHub) {
  const auto source = ParseLocation(expected.path);
  if (job.action != Action::Copy || job.sources.size() != 1 || job.sources.front() != expected.path ||
      (source.scheme != "ftp" && !source.GitHub()) || (source.GitHub() != bool(publishGitHub)) ||
      !ParseLocation(job.destination).Local() ||
      expected.directory || expected.link || !expected.sizeKnown || digest.size() != 64)
    throw std::runtime_error("Not a verified download candidate.");
  FileEntry current;
  const bool found = source.GitHub() ? StatFile(expected.path, current, control) :
                                     RecheckFtpListingEntry(source, current, control);
  if (!found || !expected.SameRevision(current))
    throw std::runtime_error(expected.path + ": source changed since comparison.");
  const auto leaf = LocationLeaf(expected.path);
  TempFile temp(leaf, expected.path, ChildLocation(job.destination, leaf));
  Sha256 received;
  Runner::Stage(expected.path, expected, temp, control, &received);
  if (received.Finish() != digest)
    throw std::runtime_error(expected.path + ": source bytes changed since comparison.");
  struct stat revision;
  if (lstat(temp.path.c_str(), &revision) || revision.st_dev != temp.file.st_dev ||
      revision.st_ino != temp.file.st_ino || revision.st_size != expected.size ||
      RemoteDigest(temp.path, control) != digest)
    throw std::runtime_error("Downloaded staging file could not be verified.");
  if (publishGitHub) return publishGitHub(temp.path, revision);
  Job publish = job;
  publish.sources = {temp.path};
  return RunComparedCopy(publish, hooks, revision);
}
Result RunVirtual(const Job &job, const Hooks &hooks) {
  Runner runner{hooks, job};
  try {
    if (job.expectedDestination.device >= 0) {
      const auto &folder = job.destinationFolder.empty()
                               ? job.destination
                               : job.destinationFolder;
      if (!IsVirtual(folder))
        runner.directories[folder] = job.expectedDestination;
    }
    runner.Guard();
    if (job.action == Action::Copy || job.action == Action::Move)
      CheckNetworkTransferDestination(job.sources, ParseLocation(job.destination), job.action == Action::Copy);
    const auto destination = ParseLocation(job.destination);
    if (job.action == Action::Rename || job.action == Action::MakeDirectory)
      destination.RequireNetworkWrite();
    if (job.action != Action::Copy) {
      for (const auto &source : job.sources)
        ParseLocation(source).RequireNetworkWrite();
    }
    const bool ftpUpload = job.action == Action::Copy && destination.Ftp();
    if (ftpUpload) {
      // Reject the entire mixed selection (including folders or replaced local rows)
      // before the first network request, naming question or remote mutation.
      for (const auto &path : job.sources) {
        struct stat info;
        if (InterruptedVolumes().ContainsResolved(path) || lstat(path.c_str(), &info) ||
            !S_ISREG(info.st_mode))
          throw std::runtime_error("FTP uploads require regular local files. Folders and links were not uploaded.");
        auto frozen = job.expectedSources.find(path);
        if (frozen != job.expectedSources.end()) CheckFrozenSource(path, frozen->second);
        ParseLocation(ChildLocation(destination.URL(), LocationLeaf(path))); // Reject line breaks.
      }
      if (!hooks.chooseFtpUploadName)
        throw std::runtime_error("Choose an FTP upload name in the copy queue. Nothing was written.");
    }
    const bool sftpDestination = (job.action == Action::Copy || job.action == Action::Move) &&
                                 destination.scheme == "sftp";
    const bool sftpDownload = job.action == Action::Copy && destination.Local() &&
        std::any_of(job.sources.begin(), job.sources.end(), [](const auto &source) {
          return ParseLocation(source).scheme == "sftp";
        });
    if (sftpDestination || sftpDownload) {
      try {
        // The displayed destination and the worker preflight both do network
        // I/O. Validate the complete frozen local selection before either.
        const auto control = runner.Control(job.destination, false);
        for (const auto &[path, expected] : job.expectedSources) {
          control.Check();
          if (InterruptedVolumes().ContainsDevice(expected.device) ||
              InterruptedVolumes().ContainsResolved(path))
            throw std::runtime_error(path + ": " + kUnavailableVolumeText);
          CheckFrozenSource(path, expected);
        }
        runner.CheckDisplayedDestination();
        if (sftpDestination)
          runner.PreflightSftpTransfer();
        else
          runner.PreflightSftpDownload();
      } catch (const Cancelled &) {
        throw;
      } catch (const std::exception &error) {
        for (const auto &source : job.sources) {
          if (!hooks.privateStaging)
            runner.RecordOutcome({source, "", "unprocessed", error.what()});
          if (hooks.fileFailed)
            hooks.fileFailed(source, error.what());
        }
        throw;
      }
    } else {
      runner.CheckDisplayedDestination();
    }
    if (job.action == Action::Trash || job.action == Action::Restore)
      throw std::runtime_error("Trash and Restore are available only on local "
                               "supported volumes. Nothing was deleted.");
    if (ParseLocation(job.destination).Archive() &&
        (job.action == Action::Copy || job.action == Action::Move ||
         job.action == Action::MakeDirectory || job.action == Action::Rename))
      throw std::runtime_error(
          "Use the archive editing actions to change a writable archive.");
    if (job.action == Action::MakeDirectory) {
      MakeFolder(job.destination, runner.Control(job.destination));
      runner.result.completed = 1;
      return runner.result;
    }
    if (hooks.checkOverwrite && job.action == Action::Copy && !IsVirtual(job.destination)) {
      size_t count = 0;
      for (const auto &source : job.sources)
        runner.CheckExistingOutputs(source, ChildLocation(job.destination, LocationLeaf(source)),
                                    runner.Control(source), count);
    }
    for (auto &source : job.sources) {
      const size_t publishedBefore = runner.publishedEntries;
      runner.enteredLocalPublisher = false;
      bool started = false;
      std::string dst;
      try {
        runner.selectedSource = source;
        runner.selectedDirectory = false;
        runner.firstOmission.clear();
        runner.unverifiedDirectory.clear();
        if (InterruptedVolumes().ContainsResolved(source))
          throw std::runtime_error(kUnavailableVolumeText);
        auto control = runner.Control(source);
        int skippedBefore = runner.result.skipped;
        if (LocationLeaf(source).empty())
          throw std::runtime_error(
              "A location root cannot be transferred or deleted");
        control.Check();
        started = true;
        dst = (job.action == Action::Rename)
                       ? job.destination
                       : ChildLocation(job.destination, LocationLeaf(source));
        if (job.action == Action::Delete) {
          if (ParseLocation(source).Archive())
            throw std::runtime_error(
                "Use Delete from archive to remove entries from a writable archive");
          const auto expected = job.expectedRemoteSources.find(source);
          if (expected == job.expectedRemoteSources.end())
            throw std::runtime_error("No confirmed network entry. Refresh and select it again.");
          const auto deletedBefore = runner.deletedEntries;
          std::string rootLimitation;
          try {
            runner.DeleteTree(source, expected->second, rootLimitation);
          } catch (...) {
            if (expected->second.directory && runner.deletedEntries != deletedBefore) {
              ++runner.result.partialDeletions;
              runner.RecordDeletion(source, "partially deleted",
                  "Deletion stopped. See individual paths for confirmed and unconfirmed removals.",
                  rootLimitation);
            }
            throw;
          }
        } else if (job.action == Action::Move || job.action == Action::Rename) {
          FileEntry current;
          try {
            current = runner.PrepareMove(source, dst, control);
          } catch (const std::exception &error) {
            runner.RecordOutcome({source, dst, "unprocessed", error.what()});
            throw;
          }
          runner.MoveNetworkEntry(source, dst, current, control);
        } else {
          const auto canonicalSource = TransferIdentity(source);
          const auto canonicalDestination = TransferIdentity(dst);
          if (canonicalDestination == canonicalSource ||
              canonicalDestination.compare(0, canonicalSource.size() + 1,
                                           canonicalSource + "/") == 0)
            throw std::runtime_error(
                "Cannot copy an entry onto itself or its descendants");
          if (ftpUpload) runner.CopyFtpFile(source, dst);
          else runner.Copy(source, dst);
        }
        if (runner.selectedDirectory && hooks.report)
          hooks.report->FinishFtpEntry(source, "folder contents unconfirmed");
        if (!runner.firstOmission.empty()) {
          runner.RecordPartialRoot(dst, publishedBefore, runner.firstOmission);
          if (runner.publishedEntries == publishedBefore && !hooks.privateStaging &&
              !(runner.selectedDirectory && hooks.report && hooks.report->IsFtpDownload()))
            runner.RecordOutcome({source, dst, "failed",
                                  runner.firstOmission});
          if (hooks.fileFailed)
            hooks.fileFailed(source, runner.firstOmission);
        } else if (runner.result.skipped == skippedBefore) {
          ++runner.result.completed;
        } else {
          runner.RecordPartialRoot(dst, publishedBefore, "Some entries were skipped.");
        }
      } catch (const RemovableCopyInterrupted &e) {
        if (hooks.report) hooks.report->FinishFtpEntry(source, "not confirmed");
        runner.RecordPartialRoot(dst, publishedBefore, e.what());
        runner.result.interruptedCopyFolder = e.folder.empty() ? job.destination : e.folder;
        runner.AddError(source + ": " + e.what());
        if (hooks.fileFailed)
          hooks.fileFailed(source, e.what());
        break;
      } catch (const Cancelled &) {
        if (hooks.report && started) hooks.report->FinishFtpEntry(source, "cancelled");
        runner.RecordPartialRoot(dst, publishedBefore, "Cancelled after publishing part of the folder.");
        throw;
      } catch (const std::exception &e) {
        if (hooks.report)
          hooks.report->FinishFtpEntry(source, runner.enteredLocalPublisher ? "not confirmed" : "failed");
        runner.RecordPartialRoot(dst, publishedBefore, e.what());
        runner.AddError(source + ": " + e.what());
        if (hooks.fileFailed)
          hooks.fileFailed(source, e.what());
        if (runner.result.cancelled)
          break;
      }
    }
  } catch (const Cancelled &) {
    runner.result.cancelled = true;
  } catch (const std::exception &e) {
    runner.AddError(e.what());
  }
  return runner.result;
}
} // namespace Listi
