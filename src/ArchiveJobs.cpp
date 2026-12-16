// SPDX-License-Identifier: MIT
#include "ArchiveJobs.h"
#include "ExtractionHistory.h"
#include "ArchiveCreationHistory.h"
#include "JobReportStore.h"
#include "ArchiveJobChecks.h"
#include "DataIsoVerification.h"
#include "DirectoryFinalization.h"
#include "EmptyAttribute.h"
#include "ArchiveMetadata.h"
#include "RemovableCopy.h"
#include "ArchiveBackend.h"
#include "ArchiveVolumes.h"
#include "ArchiveWriting.h"
#include "JobSnapshot.h"
#include "RecoveryInventory.h"
#include "HeldEntry.h"
#include "NamedEntry.h"
#include "PrivateScratch.h"
#include "StagingSpace.h"
#include <utility>
#include "VirtualFile.h"
#include <Directory.h>
#include <Entry.h>
#include <Node.h>
#include <Path.h>
#include <dirent.h>
#include <fcntl.h>
#include <fs_attr.h>
#include <sys/stat.h>
#include <unistd.h>
#include <algorithm>
#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <cctype>
#include <memory>
#include <set>

namespace Listi {
namespace {
using namespace ArchiveJobChecks;
std::string PathOf(BDirectory &dir) {
  BEntry e;
  BPath p;
  Require(dir.GetEntry(&e) == B_OK && e.GetPath(&p) == B_OK,
          "The working folder disappeared.");
  return p.Path();
}
struct Stage {
  BDirectory parent, dir;
  std::string path, leaf;
  node_ref identity;
  Result &result;
  std::optional<RecoveryRecord> recovery;
  std::optional<PinnedDirectory> namespaceParent;
  bool published = false;
  bool retainRecovery = false;
  Stage(const Job &job, Result &result, const Hooks &hooks, const std::string &outputPath = {})
      : parent(job.destinationFolder.c_str()), result(result) {
    Require(parent.InitCheck() == B_OK, "Cannot open destination folder.");
    const auto parentPath = PathOf(parent);
    node_ref parentIdentity;
    Require(parent.GetNodeRef(&parentIdentity) == B_OK,
            "Cannot identify the publication directory.");
    namespaceParent.emplace(parentPath, parentIdentity.device, parentIdentity.node);
    recovery.emplace("archive", parentPath, ".Listi-archive-stage-",
                     job.sources.empty() ? job.destination : job.sources.front(),
                     outputPath.empty() ? job.destination : outputPath);
    path = recovery->Stage();
    Require(mkdir(path.c_str(), 0700) == 0, "Cannot create archive staging folder.");
    leaf = Leaf(path);
    BEntry created(&parent, leaf.c_str(), false);
    Require(dir.SetTo(&created) == B_OK && dir.GetNodeRef(&identity) == B_OK,
            "Cannot open archive staging folder; inspect " + path);
    path = PathOf(dir);
    try {
      struct stat identity;
      Require(dir.GetStat(&identity) == B_OK, "Cannot identify archive staging directory.");
      namespaceParent->Flush([&] {
        if (hooks.proceed && !hooks.proceed())
          throw Cancelled();
      });
      recovery->Advance(RecoveryPhase::Writing, &identity);
      RegisterArchiveStage(path, identity.st_dev, identity.st_ino);
    } catch (const RemovableCopyInterrupted &) {
      throw; // Do not reenter the suspect mount while a flush is still pending.
    } catch (...) {
      node_ref named;
      if (created.GetNodeRef(&named) == B_OK &&
          named.device == identity.device && named.node == identity.node &&
          created.Remove() == B_OK) {
        try {
          namespaceParent->FlushAfterCleanup();
          recovery->Retire();
        } catch (const std::exception &) {
          // Keep the durable recovery record if the removal is uncertain.
        }
      }
      throw;
    }
  }
  void CheckInterrupted(const Result &copy) {
    if (copy.interruptedCopyFolder.empty())
      return;
    retainRecovery = true;
    throw RemovableCopyInterrupted(copy.errors.empty()
        ? "Archive transfer interrupted on a removable disk." : copy.errors.front(),
        copy.interruptedCopyFolder);
  }
  ~Stage() {
    try {
      ForgetArchiveStage(path);
      if (retainRecovery) return;
      if (published) {
        recovery->Retire();
        return;
      }
      BEntry entry(&parent, leaf.c_str(), false);
      node_ref named;
      if (entry.GetNodeRef(&named) == B_OK &&
          named.device == identity.device && named.node == identity.node &&
          RemoveStageContents(dir, identity.device) &&
          entry.GetNodeRef(&named) == B_OK &&
          named.device == identity.device && named.node == identity.node &&
          entry.Remove() == B_OK) {
        namespaceParent->FlushAfterCleanup();
        recovery->Retire();
        return;
      }
      result.errors.push_back("Could not clean the archive staging folder; inspect " +
                              path + " (show hidden files).");
    } catch (const std::exception &error) {
      try {
        if (auto interrupted = dynamic_cast<const RemovableCopyInterrupted *>(&error))
          result.interruptedCopyFolder = interrupted->folder.empty()
              ? ParentLocation(path) : interrupted->folder;
        result.errors.push_back(error.what());
      } catch (...) {
        // Do not let diagnostic allocation failures mask the original error.
      }
    }
  }
};
// The outer job owns the user-facing report. Inner copies must return failures
// directly to the caller that decides whether a snapshot is safe to publish.
Hooks InnerCopyHooks(const Hooks &hooks, bool privateDestination) {
  auto inner = hooks;
  inner.privateStaging = privateDestination;
  inner.report.reset();
  inner.fileDone = {};
  inner.fileFailed = {};
  return inner;
}

struct stat PublishNewArchive(Stage &stage, const Job &job, BEntry &published,
                              node_ref &identity, const struct stat &written,
                              const std::function<void()> &check, JobReportStore *report) {
  PinnedDirectory stagedFolder(stage.path, stage.identity.device, stage.identity.node);
  try {
    stagedFolder.Flush(check);
  } catch (const RemovableCopyInterrupted &) {
    stage.retainRecovery = true;
    throw;
  }
  const auto parent = stage.namespaceParent->Descriptor();
  FD source(openat(stagedFolder.Descriptor(), "archive", O_RDONLY | O_NOFOLLOW));
  struct stat staged;
  Require(source.n >= 0 && !fstat(source.n, &staged) && Unchanged(written, staged),
          "Archive output changed before publication.");
  Require(StagingSpaceAvailable(parent, staged.st_size),
          "Not enough confirmed space to publish the new archive.");
  check();
  stage.namespaceParent->Verify();
  FD out(openat(parent, job.entryName.c_str(), O_WRONLY | O_CREAT | O_EXCL |
                O_NOFOLLOW | O_CLOEXEC, 0600));
  if (out.n < 0) {
    if (report)
      report->CreationReached(errno == EEXIST ? CreationPhase::Occupied : CreationPhase::ReservationUnconfirmed);
    throw std::runtime_error("Cannot reserve the new archive name. No file was replaced.");
  }
  if (report) report->CreationReached(CreationPhase::Reserved);
  // The name now exists. Never unlink an uncertain destination or discard the
  // completed stage if a write, device check or directory flush fails.
  stage.retainRecovery = true;
  struct stat reserved;
  Require(!fstat(out.n, &reserved), "Cannot identify the new file. Check the destination and recovery stage.");
  try {
    if (job.archiveFormat == "iso")
      CopyDataIsoSeal(source.n, out.n);
    WriteRemovableStagingFile(std::exchange(source.n, -1), std::exchange(out.n, -1),
                              staged, [&](size_t) { check(); }, true,
                              StagingPermissions::KeepCreationMode);
  } catch (const RemovableCopyInterrupted &) {
    throw RemovableCopyInterrupted("Archive publication interrupted; the new file may be incomplete. "
                                   "The archive stage was retained.", job.destinationFolder);
  } catch (const Cancelled &) {
    stage.result.errors.push_back("Archive publication cancelled; check the incomplete destination and retained stage.");
    throw;
  } catch (const std::exception &error) {
    throw std::runtime_error(std::string("Archive publication incomplete; check the new file and retained stage: ") + error.what());
  }
  struct stat final;
  Require(!fstatat(parent, job.entryName.c_str(), &final, AT_SYMLINK_NOFOLLOW) &&
              final.st_dev == reserved.st_dev && final.st_ino == reserved.st_ino &&
              final.st_size == staged.st_size,
          "The new archive changed during publication. Check the destination and retained stage.");
  if (report) report->CreationReached(CreationPhase::Written);
  identity.device = reserved.st_dev;
  identity.node = reserved.st_ino;
  Require(published.SetTo(&stage.parent, job.entryName.c_str(), false) == B_OK,
          "Cannot locate the new archive. The recovery stage was retained.");
  return final;
}

void VerifyNewSevenZip(const std::string &path, const struct stat &published,
                       const ArchiveSecretPtr &secret, uint64_t generation,
                       const Hooks &hooks) {
  const ArchiveVolumes output{ArchiveVolumes::Single,
                              {{path, ArchivePasswordIdentity(published), published.st_size,
                                published.st_dev, published.st_ino}}};
  const auto version = output.Fingerprint();
  TransferControl verify;
  verify.archiveVersion = &version;
  verify.creationPassword = &secret;
  verify.proceed = hooks.proceed;
  if (hooks.progress)
    hooks.progress(path, 0); // Verification does not transfer any more source bytes.
  verify.Check();
  if (secret)
    CheckArchivePasswordGeneration(generation);
  Require(SevenZipFormat(path) == "7z", "The written file is not a 7z archive.");
  const auto root = OpenArchive(path, verify);
  Require(!root.empty(), "Cannot reopen the new 7z archive.");
  verify.Check();
  Require(!ListFiles(root, verify).empty(), "The new 7z archive has no visible entries.");
  verify.Check();
  if (secret)
    CheckArchivePasswordGeneration(generation);
  output.Verify();
}

std::vector<std::string> Children(const std::string &folder) {
  DIR *raw = opendir(folder.c_str());
  Require(raw, "Cannot list archive staging folder.");
  std::unique_ptr<DIR, int (*)(DIR *)> dir(raw, closedir);
  std::vector<std::string> result;
  for (;;) {
    errno = 0;
    auto child = readdir(raw);
    if (!child) {
      Require(!errno, "Cannot finish listing archive staging folder.");
      break;
    }
    if (!strcmp(child->d_name, ".") || !strcmp(child->d_name, ".."))
      continue;
    result.push_back(Join(folder, child->d_name));
  }
  std::sort(result.begin(), result.end());
  return result;
}
void RemoveTree(const std::string &path, const Hooks &hooks,
                unsigned depth = 0) {
  if (hooks.proceed && !hooks.proceed())
    throw Cancelled();
  Require(depth <= 64, "Archive edit exceeds the folder depth limit.");
  struct stat st;
  Require(!lstat(path.c_str(), &st),
          "Archive entry selected for removal disappeared.");
  Require(!S_ISLNK(st.st_mode),
          "Archive edit staging unexpectedly contains a link.");
  if (S_ISDIR(st.st_mode))
    for (const auto &child : Children(path))
      RemoveTree(child, hooks, depth + 1);
  Require(!(S_ISDIR(st.st_mode) ? rmdir(path.c_str()) : unlink(path.c_str())),
          "Cannot remove an entry from archive staging.");
}
void CopyMetadata(const std::string &fromPath, int output,
                  const Hooks &hooks) {
  struct stat st;
  BNode from(fromPath.c_str());
  Require(from.GetStat(&st) == B_OK, "Cannot inspect archive metadata.");
  struct stat staged;
  Require(!fstat(output, &staged), "Cannot inspect staged archive ownership.");
  if (st.st_uid != staged.st_uid || st.st_gid != staged.st_gid)
    Require(!fchown(output, st.st_uid, st.st_gid),
            "Cannot preserve archive owner and group. Original archive retained.");
  // Changing ownership may clear set-id bits; restore mode afterwards.
  Require(!fchmod(output, st.st_mode & 07777),
          "Cannot preserve archive permissions.");
  char name[B_ATTR_NAME_LENGTH];
  std::vector<char> bytes(65536);
  status_t status;
  while ((status = from.GetNextAttrName(name)) == B_OK) {
    if (hooks.proceed && !hooks.proceed())
      throw Cancelled();
    attr_info info;
    Require(from.GetAttrInfo(name, &info) == B_OK,
            "Archive metadata changed during editing.");
    if (!info.size) {
      RestoreEmptyAttribute(output, name, info.type);
      continue;
    }
    off_t at = 0;
    while (at < info.size) {
      auto amount = std::min<off_t>(bytes.size(), info.size - at);
      auto got = from.ReadAttr(name, info.type, at, bytes.data(), amount);
      Require(got > 0, "Cannot read archive metadata.");
      Require(fs_write_attr(output, name, info.type, at, bytes.data(), got) == got,
              "Cannot preserve archive metadata.");
      at += got;
    }
  }
  Require(status == B_ENTRY_NOT_FOUND, "Cannot enumerate archive metadata.");
}
// Apply the same subtree removal or rename to the original member headers.
// Extraction identities belong to our scratch directory, not the TAR users.
void ChangeMemberMetadataPaths(TarMemberMap &metadata, const std::string &from,
                         const std::string &to = {}) {
  auto change = [&](TarMemberMap::iterator it) {
    auto member = metadata.extract(it);
    if (!to.empty()) {
      member.key().replace(0, from.size(), to);
      Require(metadata.insert(std::move(member)).inserted,
              "Conflicting member ownership after rename. Original archive retained.");
    }
  };
  auto exact = metadata.find(from);
  if (exact != metadata.end())
    change(exact);
  const auto prefix = from + "/";
  auto it = metadata.lower_bound(prefix);
  while (it != metadata.end() && it->first.compare(0, prefix.size(), prefix) == 0)
    change(it++);
}
void VerifyMemberMetadata(const std::string &path, const std::string &format,
                     const TarMemberMap &expected, const Hooks &hooks) {
  if (expected.empty())
    return;
  TarMemberMap actual;
  Require(DetectArchiveEditFormat(path, hooks, &actual) == format,
          "Updated archive format changed. Source entries were retained.");
  for (const auto &[name, member] : expected) {
    const auto found = actual.find(name);
    Require(found != actual.end() && found->second == member,
            "Updated member metadata or ownership differs for " + name + ". Source entries were retained.");
  }
}
void VerifyMovedEntry(const std::string &, const std::string &,
                      const TransferControl &, bool exactTree = false, unsigned depth = 0);
Result RunArchiveEdit(const Job &job, const Hooks &hooks) {
  Result result;
  try {
    Require(!job.destination.empty() && !job.destinationFolder.empty(),
            "Archive edit target is missing.");
    Require(!job.sources.empty() || !job.archiveRemove.empty() ||
                !job.archiveFolders.empty() || !job.archiveRenames.empty(),
            "Choose an archive change first.");
    if (hooks.proceed && !hooks.proceed())
      throw Cancelled();
    Require(!job.archiveOutputLeaf.empty(), "Haiku cannot safely replace an existing archive. "
            "Choose a new name for the edited copy.");
    Require(ParentLocation(job.destination) == job.destinationFolder,
            "The edited copy must be in the original archive folder.");
    ValidateNewEntryName(job.destinationFolder, job.archiveOutputLeaf);
    ValidateStandaloneArchiveName(job.destinationFolder, job.archiveOutputLeaf);
    const auto savedPath = Join(job.destinationFolder, job.archiveOutputLeaf);
    Guards(job);
    VerifyArchiveSets(job);
    TarMemberMap metadata;
    const auto format = DetectArchiveEditFormat(job.destination, hooks, &metadata);
    Require(format == job.archiveFormat,
            "Archive format changed after selection.");
    const auto passwordGeneration = ArchivePasswordGeneration();
    const auto originalSet = FindArchiveVolumes(job.destination);
    ArchiveEditProtection protection(originalSet.files.front().identity,
                                     originalSet.Fingerprint());
    Stage stage(job, result, hooks, savedPath);
    const auto work = Join(PathOf(stage.dir), "contents");
    Require(!mkdir(work.c_str(), 0700),
            "Cannot create archive edit staging folder.");
    auto check = [&] {
      if (hooks.proceed && !hooks.proceed())
        throw Cancelled();
      CheckArchivePasswordGeneration(passwordGeneration);
      Guards(job);
      VerifyArchiveSets(job);
    };
    TransferControl control;
    control.proceed = [&] {
      check();
      return true;
    };
    control.progress = [&](uint64_t bytes) {
      if (hooks.progress)
        hooks.progress(job.destination, bytes);
    };
    auto internal = InnerCopyHooks(hooks, true);
    internal.proceed = [&] {
      check();
      return true;
    };
    internal.progress = [&](const std::string &, uint64_t bytes) {
      if (hooks.progress)
        hooks.progress(job.destination, bytes);
    };
    check();
    const auto root = OpenArchive(job.destination, control);
    Require(!root.empty(), "The selected file is not a supported archive.");
    auto top = ListFiles(root, control);
    if (!top.empty()) {
      Job extract;
      extract.action = Action::Copy;
      extract.destination = work;
      for (const auto &entry : top)
        extract.sources.push_back(entry.path);
      auto extraction = internal;
      extraction.conflict = {};
      auto copied = Run(extract, extraction);
      stage.CheckInterrupted(copied);
      if (copied.cancelled)
        throw Cancelled();
      Require(copied.errors.empty(), copied.errors.empty()
                                         ? "Archive extraction failed."
                                         : copied.errors.front());
      Require(!copied.skipped && copied.completed == int(extract.sources.size()),
              "Archive extraction was incomplete. The original archive was retained.");
    }
    for (const auto &member : job.archiveRemove) {
      check();
      const auto relative = MemberPath(member);
      Require(!relative.empty(), "The archive root cannot be removed.");
      const auto target = Join(work, relative);
      struct stat st;
      Require(!lstat(target.c_str(), &st),
              "An archive entry selected for removal no longer exists.");
      RemoveTree(target, internal);
      ChangeMemberMetadataPaths(metadata, relative);
    }
    for (const auto &path : job.archiveFolders) {
      check();
      const auto relative = MemberPath(path);
      Require(!relative.empty(), "The archive root already exists.");
      Require(!mkdir(Join(work, relative).c_str(), 0755),
              "Could not create archive folder. The name may already exist.");
    }
    for (const auto &change : job.archiveRenames) {
      check();
      const auto from = MemberPath(change.first),
                 to = MemberPath(change.second);
      Require(
          !from.empty() && !to.empty() && to != from &&
              to.compare(0, from.size() + 1, from + "/") != 0,
          "An archive entry cannot be moved onto itself or into its contents.");
      BEntry entry(Join(work, from).c_str(), false);
      BDirectory parent(ParentLocation(Join(work, to)).c_str());
      Require(
          entry.MoveTo(&parent, Leaf(to).c_str(), false) == B_OK,
          "Could not rename or move the archive entry. Existing entries were not replaced.");
      ChangeMemberMetadataPaths(metadata, from, to);
    }
    if (!job.sources.empty()) {
      const auto relative = MemberPath(job.archivePath),
                 target = relative.empty() ? work : Join(work, relative);
      struct stat targetStat;
      Require(!stat(target.c_str(), &targetStat) && S_ISDIR(targetStat.st_mode),
              "The destination folder inside the archive no longer exists.");
      Job add;
      add.action = Action::Copy;
      add.destination = target;
      add.destinationFolder = target;
      add.expectedDestination = {int32_t(targetStat.st_dev),
                                 int64_t(targetStat.st_ino)};
      for (const auto &source : job.sources) {
        auto location = ParseLocation(source);
        if (location.Archive() && location.archive == job.destination) {
          const auto relative = MemberPath(location.path);
          Require(!relative.empty(), "An archive cannot be added to itself.");
          const auto staged = Join(work, relative);
          struct stat st;
          Require(!lstat(staged.c_str(), &st),
                  "The source archive entry disappeared.");
          add.sources.push_back(staged);
          add.expectedSources[staged] = {int32_t(st.st_dev),
                                         int64_t(st.st_ino)};
        } else {
          add.sources.push_back(source);
          if (!IsVirtual(source))
            add.expectedSources[source] = job.expectedSources.at(source);
        }
      }
      auto adding = internal;
      // Only unpacked members inside this job's scratch tree are expendable.
      // Walk from the stage descriptor: never follow a substituted ancestor.
      adding.discardStagedMember = [&](const std::string &path, const struct stat &expected) {
        Require(path.compare(0, work.size() + 1, work + "/") == 0 && S_ISREG(expected.st_mode),
                "Cannot replace an entry outside the archive work tree.");
        const auto relative = MemberPath(path.substr(work.size() + 1));
        Require(work + "/" + relative == path, "Invalid archive work path.");
        FD pinnedStage(stage.dir.Dup());
        FD parent(openat(pinnedStage.n, "contents", O_RDONLY | O_DIRECTORY | O_NOFOLLOW));
        size_t start = 0;
        for (auto end = relative.find('/'); end != std::string::npos; end = relative.find('/', start)) {
          const auto child = relative.substr(start, end - start);
          FD next(openat(parent.n, child.c_str(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW));
          Require(next.n >= 0, "Archive work directory changed.");
          std::swap(parent.n, next.n);
          start = end + 1;
        }
        Require(parent.n >= 0, "Archive work directory changed.");
        HeldEntry old(parent.n, ParentLocation(path), Leaf(path));
        old.Take(expected);
        old.Discard();
      };
      adding.conflict = [&](const std::string &destination) {
        if (!hooks.conflict)
          return Decision::Abort;
        auto relative = destination.size() > work.size() &&
                                destination.compare(0, work.size(), work) == 0
                            ? destination.substr(work.size())
                            : std::string("/") + Leaf(destination);
        if (relative.empty() || relative.front() != '/')
          relative = "/" + relative;
        return hooks.conflict(job.destination + " → " + relative);
      };
      if (!metadata.empty()) {
        adding.fileDone = [&](const std::string &, const std::string &destination) {
          const auto name = destination.substr(work.size() + 1);
          auto replaced = metadata.find(name);
          if (replaced == metadata.end() || replaced->second.directory)
            return;
          // A replacement is not the old member. In particular, never attach
          // its set-id bits to different bytes.
          struct stat st;
          Require(!lstat(destination.c_str(), &st) && S_ISREG(st.st_mode),
                  "Cannot verify replacement TAR member: " + name);
          replaced->second.accessed.reset();
          replaced->second.changed.reset();
          replaced->second.created.reset();
          replaced->second.mode = st.st_mode & 0777;
          replaced->second.modified = st.st_mtim.tv_sec;
          replaced->second.nanoseconds = format == "cpio" ? 0 : st.st_mtim.tv_nsec;
        };
      }
      auto added = Run(add, adding);
      stage.CheckInterrupted(added);
      if (added.cancelled)
        throw Cancelled();
      Require(added.errors.empty(), added.errors.empty()
                                        ? "Could not add files to archive."
                                        : added.errors.front());
      Require(!added.skipped && added.completed == int(add.sources.size()),
              "Archive additions were incomplete. The original archive was retained.");
    }
    check();
    const auto outputPath = Join(PathOf(stage.dir), "updated");
    FD output(
        open(outputPath.c_str(), O_RDWR | O_CREAT | O_EXCL | O_NOFOLLOW, 0600));
    Require(output.n >= 0, "Cannot create updated archive output.");
    auto secret = protection.Password();
    Require(!secret || format == "zip" || format == "7z",
            "The writer cannot preserve this archive's password protection.");
    CreateArchiveOutput(output.n, format, Children(work), job.archiveLevel,
                        secret && format == "7z", secret, internal, metadata);
    Require(!fsync(output.n), "Cannot flush updated archive to disk.");
    CopyMetadata(job.destination, output.n, internal);
    if (format == "iso")
      SealDataIso(output.n, internal);
    Require(!fsync(output.n), "Cannot flush updated archive metadata.");
    check();
    struct stat verifiedOutput;
    Require(!fstat(output.n, &verifiedOutput), "Cannot identify updated archive.");
    {
      ArchiveListingScope listingScope;
      if (secret) {
        struct stat st;
        Require(!lstat(outputPath.c_str(), &st),
                "Updated archive disappeared before verification.");
        RememberArchivePassword(ArchivePasswordIdentity(st), secret,
                                passwordGeneration);
        RememberArchivePassword(FindArchiveVolumes(outputPath).Fingerprint(),
                                secret, passwordGeneration);
      }
      TransferControl verify;
      verify.proceed = internal.proceed;
      // Report the verification phase without double-counting transfer bytes.
      verify.progress = [&](uint64_t) {
        if (hooks.progress)
          hooks.progress(job.destination, 0);
      };
      VerifyMemberMetadata(outputPath, format, metadata, internal);
      const auto root = OpenArchive(outputPath, verify);
      Require(
          !root.empty(),
          "Updated archive could not be reopened. Original archive was retained.");
      const auto children = Children(work);
      Require(
          ListFiles(root, verify).size() == children.size(),
          "Updated archive has a different member set. Original archive was retained.");
      for (const auto &child : children)
        VerifyMovedEntry(child, ChildLocation(root, Leaf(child)), verify, true);
      check();
    }
    stage.recovery->Advance(RecoveryPhase::Ready);
    stage.recovery->Advance(RecoveryPhase::Publishing);
    // Journal writes and callbacks can take time. Never adopt a fresh baseline
    // here: the output was built from the revision captured before extraction.
    check();
    originalSet.Verify();
    FD parent(stage.parent.Dup()), stageDir(stage.dir.Dup());
    Require(parent.n >= 0 && stageDir.n >= 0,
            "Cannot open the archive directory before publishing. Original archive was retained.");
    struct stat original, named;
    Require(!lstat(job.destination.c_str(), &original) &&
                ArchivePasswordIdentity(original) == originalSet.files.front().identity,
            "The source archive changed while it was being edited.");
    FD input(openat(stageDir.n, "updated", O_RDONLY | O_NOFOLLOW));
    Require(input.n >= 0 && !fstat(input.n, &named) && Unchanged(verifiedOutput, named) &&
                original.st_mode == named.st_mode && original.st_uid == named.st_uid &&
                original.st_gid == named.st_gid,
            "The verified archive output or its metadata changed.");
    Require(StagingSpaceAvailable(parent.n, verifiedOutput.st_size),
            "Not enough space to publish the edited archive copy.");
    auto checkpoint = [&] {
      check();
      stage.namespaceParent->Verify();
      return true;
    };
    checkpoint();
    ValidateStandaloneArchiveName(job.destinationFolder, job.archiveOutputLeaf);
    FD final(openat(parent.n, job.archiveOutputLeaf.c_str(),
                    O_RDWR | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600));
    Require(final.n >= 0, savedPath + ": cannot claim new archive name. No file was replaced.");
    stage.retainRecovery = true;
    struct stat published;
    try {
      FD writer(dup(final.n));
      Require(writer.n >= 0, "Cannot pin archive output.");
      WriteRemovableStagingFile(std::exchange(input.n, -1), std::exchange(writer.n, -1),
                                verifiedOutput, [&](size_t) { checkpoint(); },
                                false, StagingPermissions::KeepCreationMode);
      Hooks metadataHooks;
      metadataHooks.proceed = checkpoint;
      CopyMetadata(outputPath, final.n, metadataHooks);
      Require(!fsync(final.n) && !fstat(final.n, &published) &&
                  published.st_mode == original.st_mode && published.st_uid == original.st_uid &&
                  published.st_gid == original.st_gid && published.st_size == verifiedOutput.st_size &&
                  published.st_mtim.tv_sec == verifiedOutput.st_mtim.tv_sec &&
                  published.st_mtim.tv_nsec == verifiedOutput.st_mtim.tv_nsec,
              "Could not confirm the published archive copy.");
      VerifyMovedEntry(outputPath, savedPath, TransferControl{checkpoint});
      Require(!fstat(output.n, &named) && Unchanged(verifiedOutput, named),
              "Verified archive stage changed during publication.");
      stage.namespaceParent->Flush(checkpoint);
      ValidateStandaloneArchiveName(job.destinationFolder, job.archiveOutputLeaf);
      Require(!fstatat(parent.n, job.archiveOutputLeaf.c_str(), &named, AT_SYMLINK_NOFOLLOW) &&
                  Unchanged(published, named),
              "Published archive copy moved or changed.");
    } catch (...) {
      result.errors.push_back("Edited copy not confirmed. Inspect " + savedPath +
                              " and verified output at " + outputPath + ". Original archive retained.");
      throw;
    }
    const auto identity = ArchivePasswordIdentity(published);
    ArchiveVolumes receipt;
    receipt.files.push_back({savedPath, identity, published.st_size,
                             published.st_dev, published.st_ino});
    result.publishedArchiveVersion = receipt.Fingerprint();
    try {
      stage.recovery->Advance(RecoveryPhase::Published);
    } catch (const std::exception &error) {
      throw std::runtime_error(savedPath + ": edited copy was published, but recovery bookkeeping failed: " +
                               error.what());
    }
    stage.retainRecovery = false;
    if (secret)
      try {
        RememberArchivePassword(identity, secret, passwordGeneration);
        RememberArchivePassword(result.publishedArchiveVersion, secret,
                                passwordGeneration);
      } catch (
          ...) { /* Password caching is optional after the archive is durable. */
      }
    result.completed = 1;
    result.completedRoots.push_back({job.destination, savedPath});
    if (hooks.fileDone)
      hooks.fileDone(job.destination, savedPath);
  } catch (const RemovableCopyInterrupted &error) {
    result.interruptedCopyFolder = error.folder.empty() ? job.destinationFolder : error.folder;
    result.errors.push_back(error.what());
  } catch (const Cancelled &) {
    result.cancelled = true;
  } catch (const std::exception &e) {
    result.errors.push_back(e.what());
  }
  return result;
}
// Compare the durable destination's decoded bytes with the private source
// snapshot. A directory merge may retain additional destination entries.
void VerifyMovedEntry(const std::string &local, const std::string &destination,
                      const TransferControl &control, bool exactTree, unsigned depth) {
  control.Check();
  Require(depth <= 64, "Move verification exceeds the folder depth limit.");
  struct stat st;
  FileEntry target;
  Require(!lstat(local.c_str(), &st) && !S_ISLNK(st.st_mode) &&
              StatFile(destination, target, control) && !target.link &&
              bool(S_ISDIR(st.st_mode)) == target.directory,
          "Destination verification failed. Source entries were retained.");
  if (S_ISDIR(st.st_mode)) {
    const auto children = Children(local);
    if (exactTree)
      Require(ListFiles(destination, control).size() == children.size(),
              "Updated archive has a different member set. Original archive was retained.");
    for (const auto &child : children)
      VerifyMovedEntry(child, ChildLocation(destination, Leaf(child)), control,
                       exactTree, depth + 1);
    return;
  }
  Require(
      S_ISREG(st.st_mode) && target.sizeKnown && target.size == st.st_size,
      "Destination size verification failed. Source entries were retained.");
  FD input(open(local.c_str(), O_RDONLY | O_NOFOLLOW));
  Require(input.n >= 0, "Cannot read move verification snapshot.");
  std::vector<char> buffer(65536);
  int64_t total = 0;
  ReadFile(
      destination,
      [&](const char *bytes, size_t size) {
        Require(size <= uint64_t(st.st_size - total),
                "Destination verification exceeded the expected content size.");
        while (size) {
          control.Check();
          const auto amount = std::min(size, buffer.size());
          size_t have = 0;
          while (have < amount) {
            auto n = read(input.n, buffer.data() + have, amount - have);
            if (n < 0 && errno == EINTR)
              continue;
            Require(n > 0, "Move verification snapshot is incomplete.");
            have += n;
          }
          Require(!memcmp(bytes, buffer.data(), amount),
                  "Destination bytes differ. Source entries were retained.");
          total += amount;
          bytes += amount;
          size -= amount;
        }
      },
      control);
  Require(
      total == st.st_size,
      "Destination verification was incomplete. Source entries were retained.");
}

}
Result RunArchiveJob(const Job &job, const Hooks &hooks) {
  if (job.action == Action::MoveArchive) {
    Result refused;
    if (hooks.proceed && !hooks.proceed())
      refused.cancelled = true;
    else
      refused.errors.emplace_back("Haiku cannot safely replace an existing archive during Move. "
                                  "Use Copy; no source entries were removed.");
    return refused;
  }
  if (job.action == Action::EditArchive)
    return RunArchiveEdit(job, hooks);
  Result result;
  std::set<std::string> completedPaths;
  std::string lastProgressPath;
  Hooks tracked = hooks;
  tracked.report.reset(); // Inner writers do not report public input/member deliveries.
  if (hooks.fileDone)
    tracked.progress = [&](const std::string &path, uint64_t bytes) {
      if (completedPaths.empty() || path != lastProgressPath) {
        completedPaths.insert(path);
        lastProgressPath = path;
      }
      if (hooks.progress)
        hooks.progress(path, bytes);
    };
  try {
    Require(!job.sources.empty(), "Archive source selection is empty.");
    for (const auto &source : job.sources)
      Require(job.expectedSources.count(LocalSource(source)),
              "Archive source identity is missing.");
    Guards(job);
    VerifyArchiveSets(job);
    Require(!job.destinationFolder.empty() && !job.entryName.empty(),
            "Archive destination is missing.");
    struct stat target;
    const bool occupied = lstat(job.destination.c_str(), &target) == 0;
    const bool missing = !occupied && errno == ENOENT;
    if (occupied && job.action == Action::CreateArchive && hooks.report)
      hooks.report->CreationReached(CreationPhase::Occupied);
    Require(missing,
            "The destination already exists or is unavailable. Choose another name; nothing was replaced.");
    std::string resolvedFolder;
    for (const auto &source : job.sources) {
      if (IsVirtual(source))
        continue;
      if (resolvedFolder.empty()) {
        std::unique_ptr<char, decltype(&free)> destination(
            realpath(job.destinationFolder.c_str(), nullptr), free);
        Require(bool(destination), "Cannot resolve archive paths.");
        resolvedFolder = destination.get();
      }
      std::unique_ptr<char, decltype(&free)> resolvedSource(
          realpath(source.c_str(), nullptr), free);
      Require(bool(resolvedSource), "Cannot resolve archive paths.");
      const std::string from = resolvedSource.get();
      Require(resolvedFolder != from &&
                  resolvedFolder.rfind(Join(from, ""), 0) != 0,
              "Choose a destination outside the selected folder.");
    }
    Stage stage(job, result, hooks);
    Guards(job);
    auto check = [&] {
      if (hooks.proceed && !hooks.proceed())
        throw Cancelled();
      Guards(job);
    };
    check();
    BEntry publish;
    node_ref publishIdentity;
    struct stat writtenArchive, publishedArchive;
    ArchiveSecretPtr verificationSecret;
    uint64_t passwordGeneration = 0;
    if (job.action == Action::CreateArchive) {
      auto path = Join(PathOf(stage.dir), "archive");
      FD output(
          open(path.c_str(), O_RDWR | O_CREAT | O_EXCL | O_NOFOLLOW, 0600));
      Require(output.n >= 0, "Cannot create archive output.");
      if (hooks.report) hooks.report->CreationReached(CreationPhase::PrivateStaging);
      if (job.archiveFormat == "7z" && job.archivePasswordToken)
        passwordGeneration = ArchivePasswordGeneration();
      auto secret = TakeArchiveCreationPassword(job.archivePasswordToken);
      Require(
          !secret || job.archiveFormat == "zip" || job.archiveFormat == "7z",
          "The selected archive format does not support password protection.");
      Require(!job.archiveEncryptNames || (secret && job.archiveFormat == "7z"),
              "Only encrypted 7z archives can hide file names.");
      CreateArchiveOutput(output.n, job.archiveFormat, job.sources,
                          job.archiveLevel, job.archiveEncryptNames, secret,
                          tracked);
      if (job.archiveFormat == "7z")
        verificationSecret = std::move(secret);
      if (job.archiveFormat == "iso")
        SealDataIso(output.n, tracked);
      Require(!fsync(output.n), "Cannot flush archive to disk.");
      Require(!fstat(output.n, &writtenArchive) &&
                  publish.SetTo(&stage.dir, "archive", false) == B_OK,
              "Archive output disappeared.");
      publishIdentity.device = writtenArchive.st_dev;
      publishIdentity.node = writtenArchive.st_ino;
    } else {
      std::vector<std::pair<std::string, struct stat>> original;
      for (const auto &item : job.expectedSources) {
        struct stat s;
        Require(!lstat(item.first.c_str(), &s), "Archive disappeared.");
        original.push_back({item.first, s});
      }
      TransferControl control;
      control.proceed = [&] {
        check();
        return true;
      };
      auto selected = job.sources;
      if (!IsVirtual(selected[0])) {
        const auto root = OpenArchive(selected[0], control);
        Require(!root.empty(), "The selected file is not a supported archive.");
        selected.clear();
        for (const auto &entry : ListFiles(root, control))
          selected.push_back(entry.path);
      }
      Job copy;
      copy.sources = selected;
      copy.destination = PathOf(stage.dir);
      auto guarded = InnerCopyHooks(tracked, true);
      // A staged completion is evidence about the private tree only. Resolve
      // it to a delivery only after the single public directory commit.
      if (hooks.report) {
        for (const auto &path : selected)
          hooks.report->ExtractionMember(path, LocationLeaf(path), "not confirmed");
        guarded.fileFailed = [&](const std::string &path, const std::string &) {
          hooks.report->ExtractionMember(path, LocationLeaf(path), "failed");
        };
      }
      if (hooks.fileDone || hooks.report)
        guarded.fileDone = [&](const std::string &path, const std::string &destination) {
          if (hooks.fileDone) completedPaths.insert(path);
          if (hooks.report && destination.compare(0, copy.destination.size() + 1, copy.destination + "/") == 0)
            hooks.report->ExtractionMember(path, destination.substr(copy.destination.size() + 1), "staged");
        };
      guarded.proceed = [&] {
        check();
        return true;
      };
      auto copied = Run(copy, guarded);
      stage.CheckInterrupted(copied);
      if (copied.cancelled)
        throw Cancelled();
      Require(copied.errors.empty(),
              copied.errors.empty() ? "" : copied.errors.front());
      Require(
          !copied.skipped && copied.completed == int(copy.sources.size()),
          "Archive contents were not fully copied; extraction was not published.");
      for (const auto &item : original) {
        struct stat s;
        Require(!lstat(item.first.c_str(), &s) && Unchanged(item.second, s),
                "Archive changed during extraction.");
      }
      // Member directories were finalized by Run before reporting success.
      // Cover the staging root itself, including a completely empty archive.
      PinnedDirectory directory(stage.path, stage.identity.device,
                                stage.identity.node);
      try {
        directory.Flush(check);
      } catch (const RemovableCopyInterrupted &) {
        stage.retainRecovery = true;
        throw;
      }
      Require(stage.dir.GetEntry(&publish) == B_OK,
              "Extraction staging folder disappeared.");
      publishIdentity = stage.identity;
    }
    check();
    stage.recovery->Advance(RecoveryPhase::Ready);
    stage.recovery->Advance(RecoveryPhase::Publishing);
    Guards(job);
    VerifyArchiveSets(job);
    stage.namespaceParent->Verify();
    auto verifyOutput = [&] {
      node_ref current;
      Require(publish.GetNodeRef(&current) == B_OK && current == publishIdentity,
              "Archive job output was replaced.");
    };
    verifyOutput();
    if (job.action == Action::CreateArchive) {
      publishedArchive = PublishNewArchive(stage, job, publish, publishIdentity,
                                           writtenArchive, check, hooks.report.get());
    } else {
      // Haiku checks a directory's destination separately from its rename.
      if (hooks.report) hooks.report->ExtractionPublished(ExtractionPublication::Attempted);
      const status_t moved = publish.MoveTo(&stage.parent, job.entryName.c_str(), false);
      if (hooks.report && moved == B_FILE_EXISTS)
        hooks.report->ExtractionPublished(ExtractionPublication::NotPublished);
      Require(moved == B_OK, "Could not publish the extracted folder. Check the destination.");
      stage.published = true;
      if (hooks.report) hooks.report->ExtractionPublished(ExtractionPublication::Published);
    }
    stage.retainRecovery = true;
    try {
      stage.namespaceParent->Flush(check);
      verifyOutput();
    } catch (const Cancelled &) {
      result.errors.push_back("Result published, but directory durability after restart is unknown.");
      throw;
    } catch (const RemovableCopyInterrupted &error) {
      throw RemovableCopyInterrupted(std::string("Result published: ") + error.what(),
                                     error.folder);
    } catch (const std::runtime_error &error) {
      throw std::runtime_error(std::string("Result published: ") + error.what());
    }
    if (job.action == Action::CreateArchive && job.archiveFormat == "7z") {
      try {
        VerifyNewSevenZip(job.destination, publishedArchive, verificationSecret,
                          passwordGeneration, hooks);
        verificationSecret.reset();
        Guards(job);
        stage.namespaceParent->Verify();
        verifyOutput();
      } catch (...) {
        result.errors.emplace_back("7z archive written but not confirmed. Check the destination "
                                   "and retained recovery stage.");
        throw;
      }
    }
    stage.recovery->Advance(RecoveryPhase::Published);
    stage.retainRecovery = false;
    result.completed = 1;
    if (hooks.report) {
      if (job.action == Action::CreateArchive)
        hooks.report->CreationReached(CreationPhase::Confirmed);
      else
        hooks.report->ExtractionPublished(ExtractionPublication::Confirmed);
    }
    if (hooks.fileDone) {
      completedPaths.insert(job.sources.begin(), job.sources.end());
      for (const auto &source : completedPaths)
        hooks.fileDone(source, job.destination);
    }
  } catch (const RemovableCopyInterrupted &error) {
    result.interruptedCopyFolder = error.folder.empty() ? job.destinationFolder : error.folder;
    result.errors.push_back(error.what());
  } catch (const Cancelled &) {
    result.cancelled = true;
  } catch (const std::exception &e) {
    result.errors.push_back(e.what());
  }
  return result;
}
}
