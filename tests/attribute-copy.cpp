// SPDX-License-Identifier: MIT
#include "FileOperation.h"
#include "EmptyAttribute.h"
#include <Node.h>
#include <TypeConstants.h>
#include <fs_attr.h>
#include <cstdarg>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <fcntl.h>
#include <iostream>
#include <iterator>
#include <vector>
#include <sys/stat.h>
#include <unistd.h>
namespace {
constexpr timespec kCopyTime{1700000000, 1L << 27}; // Exactly representable by BFS.
constexpr char kFinalName[] = "test-image.png";
enum class ExtTrial { Reduced, TruncatedAfterProbe, Substituted, AlteredBytes, AlteredTime };

bool SameNode(const struct stat &a, const struct stat &b) {
  return a.st_ino == b.st_ino && a.st_dev == b.st_dev;
}

struct ExtFixture {
  ExtTrial trial;
  std::string destination;
  std::string payload;
  struct stat directory{}, stage{}, final{};
  unsigned finalTimeWrites = 0;
  bool injected = false;
};

// Enabled only during a trial in its freshly created EXT subdirectory.
ExtFixture *fixture = nullptr;

void ObserveTime(struct stat &st) {
  if (!fixture || st.st_mtim.tv_sec != kCopyTime.tv_sec)
    return;
  // Inode allocation on Haiku EXT is not deterministic: simulate a stage
  // that retains the fraction without weakening identity or other metadata.
  if (SameNode(st, fixture->stage) ||
      (SameNode(st, fixture->final) && fixture->trial == ExtTrial::TruncatedAfterProbe &&
       fixture->finalTimeWrites == 1))
    st.st_mtim.tv_nsec = kCopyTime.tv_nsec;
}
}

extern "C" int __real_openat(int, const char *, int, ...);
extern "C" int __real_fstat(int, struct stat *);
extern "C" int __real_fstatat(int, const char *, struct stat *, int);
extern "C" int __real_futimens(int, const timespec *);
extern "C" ssize_t __real_pread(int, void *, size_t, off_t);

extern "C" int __wrap_openat(int parent, const char *name, int flags, ...) {
  if (!(flags & O_CREAT))
    return __real_openat(parent, name, flags);
  va_list args;
  va_start(args, flags);
  const int mode = va_arg(args, int);
  va_end(args);
  const int fd = __real_openat(parent, name, flags, mode);
  if (fixture && fd >= 0 && (flags & O_EXCL)) {
    struct stat directory;
    if (__real_fstat(parent, &directory) == 0 && SameNode(directory, fixture->directory)) {
      if (strncmp(name, ".listi-copy-", 12) == 0)
        __real_fstat(fd, &fixture->stage);
      else if (strcmp(name, kFinalName) == 0)
        __real_fstat(fd, &fixture->final);
    }
  }
  return fd;
}

extern "C" int __wrap_fstat(int fd, struct stat *st) {
  const int status = __real_fstat(fd, st);
  if (status == 0)
    ObserveTime(*st);
  return status;
}

extern "C" int __wrap_fstatat(int fd, const char *name, struct stat *st, int flags) {
  const int status = __real_fstatat(fd, name, st, flags);
  if (status == 0)
    ObserveTime(*st);
  return status;
}

extern "C" int __wrap_futimens(int fd, const timespec times[2]) {
  struct stat st;
  if (!fixture || !times || __real_fstat(fd, &st) != 0 || !SameNode(st, fixture->final))
    return __real_futimens(fd, times);
  // Model an inode where requested fractions are lost. In the regression
  // trial only the first observation reports support, as though another
  // writer then reset the fraction on a file that should still have it.
  const timespec secondsOnly[] = {times[0], {times[1].tv_sec, 0}};
  ++fixture->finalTimeWrites;
  return __real_futimens(fd, secondsOnly);
}

extern "C" ssize_t __wrap_pread(int fd, void *buffer, size_t size, off_t offset) {
  struct stat st;
  if (!fixture || offset != 0 || fixture->injected || fixture->trial == ExtTrial::Reduced ||
      fixture->trial == ExtTrial::TruncatedAfterProbe || __real_fstat(fd, &st) != 0 ||
      !SameNode(st, fixture->final))
    return __real_pread(fd, buffer, size, offset);

  const timespec original[] = {st.st_atim, st.st_mtim};
  switch (fixture->trial) {
    case ExtTrial::Substituted: {
      // Replace only this test's named leaf; the reader still owns its fd.
      const auto path = Listi::Join(fixture->destination, kFinalName);
      const auto displaced = Listi::Join(fixture->destination, "original-inode");
      if (rename(path.c_str(), displaced.c_str()) == 0) {
        const int replacement = open(path.c_str(), O_WRONLY | O_CREAT | O_EXCL, 0600);
        if (replacement >= 0) {
          const bool written = write(replacement, fixture->payload.data(), fixture->payload.size()) ==
              ssize_t(fixture->payload.size());
          const bool modeSet = fchmod(replacement, st.st_mode & 07777) == 0;
          const bool dated = __real_futimens(replacement, original) == 0;
          fixture->injected = close(replacement) == 0 && written && modeSet && dated;
        }
      }
      break;
    }
    case ExtTrial::AlteredBytes:
      // Leave size and mtime unchanged so only readback detects the byte error.
      fixture->injected = pwrite(fd, "I", 1, 0) == 1 && __real_futimens(fd, original) == 0;
      break;
    case ExtTrial::AlteredTime: {
      const timespec changed[] = {st.st_atim, {st.st_mtim.tv_sec + 1, 0}};
      fixture->injected = __real_futimens(fd, changed) == 0;
      break;
    }
    case ExtTrial::Reduced:
    case ExtTrial::TruncatedAfterProbe:
      break;
  }
  return __real_pread(fd, buffer, size, offset);
}

int main() {
  char pattern[]="/boot/home/Listi-attributes-XXXXXX";
  char *root=mkdtemp(pattern);if(!root)return 2;
  int checks=0,failures=0;
  auto check=[&](bool ok,const char *label){++checks;failures+=!ok;std::cout<<(ok?"PASS ":"FAIL ")<<label<<std::endl;};
  std::string base=root,source=base+"/source",dest=base+"/dest";
  mkdir(source.c_str(),0755);mkdir(dest.c_str(),0755);
  {std::ofstream f(source+"/file");f<<"payload";}
  BNode folder(source.c_str()),file((source+"/file").c_str());
  attr_info info{};
  int32 number=42;
  const char label[]="folder metadata";
  check(file.WriteAttr("Listi:number",B_INT32_TYPE,0,&number,sizeof(number))==sizeof(number),"native fixture has typed integer file attribute");
  check(folder.WriteAttr("Listi:label",B_STRING_TYPE,0,label,sizeof(label))==sizeof(label),"native fixture has string folder attribute");
  std::string large(150000,'x');file.WriteAttr("Listi:large",B_RAW_TYPE,0,large.data(),large.size());
  Listi::Job job;job.sources={source};job.destination=dest;
  auto result=Listi::Run(job,{});
  check(result.errors.empty(),"copy completes without metadata error");
  BNode copiedFile((dest+"/source/file").c_str()),copiedFolder((dest+"/source").c_str());
  int32 copiedNumber=0;char copiedLabel[sizeof(label)]={};
  check(copiedFile.GetAttrInfo("Listi:number",&info)==B_OK && info.size==sizeof(number) && info.type==B_INT32_TYPE && copiedFile.ReadAttr("Listi:number",B_INT32_TYPE,0,&copiedNumber,sizeof(copiedNumber))==sizeof(copiedNumber) && copiedNumber==number,"file attribute type and integer value preserved");
  check(copiedFolder.GetAttrInfo("Listi:label",&info)==B_OK && info.type==B_STRING_TYPE && copiedFolder.ReadAttr("Listi:label",B_STRING_TYPE,0,copiedLabel,sizeof(copiedLabel))==sizeof(copiedLabel) && std::string(copiedLabel)==label,"folder attribute type and value preserved");
  std::string actual(large.size(),' ');
  check(copiedFile.ReadAttr("Listi:large",B_RAW_TYPE,0,actual.data(),actual.size())==ssize_t(actual.size()) && actual==large,"multi-chunk attribute preserved");
  const char conflicting[]="other metadata!";
  check(copiedFolder.WriteAttr("Listi:label",B_STRING_TYPE,0,conflicting,sizeof(conflicting))==sizeof(conflicting),
        "merged destination has distinct folder metadata");
  Listi::Job move{Listi::Action::Move,{source},dest};
  Listi::Hooks replace;
  replace.conflict=[](const std::string&){return Listi::Decision::Replace;};
  auto merged=Listi::Run(move,replace);
  check(!merged.errors.empty() && !merged.completed &&
            access((source+"/file").c_str(),F_OK)==0 &&
            copiedFolder.ReadAttr("Listi:label",B_STRING_TYPE,0,copiedLabel,sizeof(copiedLabel))==sizeof(conflicting) &&
            std::string(copiedLabel)==conflicting,
        "moving onto a folder with different attribute bytes preserves both trees");
  check(copiedFolder.WriteAttr("Listi:label",B_STRING_TYPE,0,label,sizeof(label))==sizeof(label),
        "restore matching destination attribute");
  check(unlink((dest+"/source/file").c_str()) == 0, "leave an unused leaf in matching merge");
  merged=Listi::Run(move,replace);
  check(merged.errors.empty() && merged.completed==1 && access(source.c_str(),F_OK)!=0,
        "matching folder attributes allow a merged move");
  // BFS can retain a zero-length typed attribute after truncating an
  // inode-backed attribute. A zero-byte WriteAttr alone may do nothing.
  const std::string tagged = base + "/empty-tagged";
  const std::string original = dest + "/empty-tagged";
  { std::ofstream(tagged) << "replacement"; }
  { std::ofstream(original) << "original"; }
  BNode taggedNode(tagged.c_str());
  constexpr const char *emptyName = "Listi:empty";
  check(taggedNode.WriteAttr(emptyName, B_RAW_TYPE, 0, large.data(),
                            large.size()) == ssize_t(large.size()),
        "create file-backed typed attribute");
  int truncated = fs_open_attr(tagged.c_str(), emptyName, B_RAW_TYPE,
                               O_WRONLY | O_TRUNC | O_CREAT);
  check(truncated >= 0 && fs_close_attr(truncated) == 0 &&
            taggedNode.GetAttrInfo(emptyName, &info) == B_OK &&
            info.type == B_RAW_TYPE && info.size == 0,
        "truncation leaves a present zero-byte typed BFS attribute");

  // The ext-to-BFS copy path seeds only newly owned, pinned outputs.
  const int ownedFD = open(tagged.c_str(), O_RDWR);
  const char existingBytes[] = "not ours";
  check(ownedFD >= 0 && taggedNode.WriteAttr("Listi:occupied", B_STRING_TYPE, 0,
            existingBytes, sizeof(existingBytes)) == sizeof(existingBytes),
        "create distinct destination metadata");
  char savedBytes[sizeof(existingBytes)] = {};
  check(Listi::RestoreNewEmptyAttribute(ownedFD, "Listi:occupied", B_RAW_TYPE) == B_FILE_EXISTS &&
            taggedNode.GetAttrInfo("Listi:occupied", &info) == B_OK && info.type == B_STRING_TYPE &&
            info.size == sizeof(existingBytes) && taggedNode.ReadAttr("Listi:occupied", info.type, 0,
                savedBytes, sizeof(savedBytes)) == sizeof(savedBytes) &&
            !memcmp(existingBytes, savedBytes, sizeof(existingBytes)),
        "occupied attribute is never seeded, truncated or retyped");
  check(Listi::RestoreNewEmptyAttribute(ownedFD, "Listi:owned-empty", B_RAW_TYPE) == B_OK &&
            taggedNode.GetAttrInfo("Listi:owned-empty", &info) == B_OK &&
            info.type == B_RAW_TYPE && info.size == 0,
        "new BFS attribute reads back with exact empty length and type");
  check(taggedNode.RemoveAttr("Listi:occupied") == B_OK &&
            taggedNode.RemoveAttr("Listi:owned-empty") == B_OK && close(ownedFD) == 0,
        "remove only owned fixture metadata");
  Listi::Job overwrite{Listi::Action::Copy, {tagged}, dest};
  Listi::Hooks separate;
  separate.copyConflict=[](const Listi::CopyConflict&){return Listi::Decision::KeepBoth;};
  auto refused = Listi::Run(overwrite, separate);
  std::string stored;
  std::ifstream(original) >> stored;
  check(refused.completed == 0 && !refused.errors.empty() &&
            refused.errors.front().find(emptyName) != std::string::npos &&
            stored == "original" && taggedNode.GetAttrInfo(emptyName, &info) == B_OK &&
            info.size == 0 && info.type == B_RAW_TYPE,
        "refused empty attribute leaves original destination and source metadata intact");
  // A same-volume folder merge stages its children before removing them.
  // Haiku links can have their own attributes even when their target is absent.
  const std::string linkFolder = base + "/links";
  const std::string mergedFolder = dest + "/links";
  const std::string originalLink = linkFolder + "/broken";
  const std::string movedLink = mergedFolder + "/broken";
  mkdir(linkFolder.c_str(), 0755);
  mkdir(mergedFolder.c_str(), 0755);
  check(symlink("not-present", originalLink.c_str()) == 0,
        "create a dangling symbolic link");
  BNode linkNode(originalLink.c_str());
  check(linkNode.WriteAttr("Listi:number", B_INT32_TYPE, 0, &number,
                           sizeof(number)) == sizeof(number),
        "attach a typed attribute to the symbolic link itself");
  struct timespec linkTimes[2] = {{1100000000, 0}, {1200000000, 0}};
  check(utimensat(AT_FDCWD, originalLink.c_str(), linkTimes, AT_SYMLINK_NOFOLLOW) == 0,
        "set the time on the symbolic link itself");
  auto linkMerge = Listi::Run({Listi::Action::Move, {linkFolder}, dest}, {});
  BNode movedNode(movedLink.c_str());
  int32 movedNumber = 0;
  char linkText[64];
  ssize_t length = readlink(movedLink.c_str(), linkText, sizeof(linkText));
  struct stat movedStat;
  check(linkMerge.completed == 1 && linkMerge.errors.empty() &&
            lstat(movedLink.c_str(), &movedStat) == 0 &&
            movedStat.st_mtim.tv_sec == linkTimes[1].tv_sec &&
            length > 0 && std::string(linkText, length) == "not-present" &&
            movedNode.ReadAttr("Listi:number", B_INT32_TYPE, 0, &movedNumber,
                               sizeof(movedNumber)) == sizeof(movedNumber) &&
            movedNumber == number && access(linkFolder.c_str(), F_OK) != 0,
        "merged move preserves a dangling link and its typed metadata");
  if (const char *extRoot = std::getenv("LISTI_TEST_EXT4_DIR")) {
    const std::string extPattern = Listi::Join(extRoot, "Listi-attributes-XXXXXX");
    std::vector<char> extPath(extPattern.begin(), extPattern.end());
    extPath.push_back('\0');
    const char *extFixture = mkdtemp(extPath.data());
    check(extFixture != nullptr, "make isolated fixture on EXT");
    if (extFixture) {
      const std::string ext = extFixture;
      const std::string image = Listi::Join(base, "test-image.png");
      const std::string plain = Listi::Join(base, "untagged");
      const std::string published = Listi::Join(ext, "test-image.png");
      const std::string payload("image\0payload", 13);
      constexpr char mime[] = "image/png";
      { std::ofstream(image, std::ios::binary) << payload; }
      { std::ofstream(plain) << "untagged"; }
      BNode imageNode(image.c_str());
      check(imageNode.WriteAttr("BEOS:TYPE", B_MIME_STRING_TYPE, 0, mime, sizeof(mime)) ==
                sizeof(mime),
            "tag fixture with native BEOS:TYPE");
      const auto bytes = [](const std::string &path) {
        std::ifstream file(path, std::ios::binary);
        return std::string(std::istreambuf_iterator<char>(file),
                           std::istreambuf_iterator<char>());
      };
      const timespec whole[] = {{kCopyTime.tv_sec, 0}, {kCopyTime.tv_sec, 0}};
      check(utimensat(AT_FDCWD, plain.c_str(), whole, 0) == 0,
            "set exactly representable timestamp on untagged fixture");
      Listi::Job extCopy{Listi::Action::Copy, {image}, ext};
      const auto limited = Listi::Run(extCopy, {});
      check(limited.completed == 1 && limited.errors.empty() &&
                limited.copyLimitations && !limited.outcomes.empty() &&
                limited.outcomes.front().detail.find("source attributes were not copied") !=
                    std::string::npos &&
                bytes(published) == payload && bytes(image) == payload &&
                imageNode.GetAttrInfo("BEOS:TYPE", &info) == B_OK,
            "EXT copy publishes the exact file bytes and reports omitted attributes");
      for (const auto &error : limited.errors)
        std::cout << error << '\n';

      const std::string existing = "existing destination";
      { std::ofstream(published, std::ios::binary) << existing; }
      Listi::Hooks keepBoth;
      keepBoth.copyConflict = [](const Listi::CopyConflict &) {
        return Listi::Decision::KeepBoth;
      };
      const auto duplicate = Listi::Run(extCopy, keepBoth);
      check(duplicate.completed == 1 && duplicate.errors.empty() &&
                duplicate.copyLimitations &&
                bytes(Listi::Join(ext, "test-image (2).png")) == payload &&
                bytes(published) == existing,
            "Keep both retains existing EXT file and omission warning");
      for (const auto &error : duplicate.errors)
        std::cout << error << '\n';

      const auto untagged = Listi::Run({Listi::Action::Copy, {plain}, ext}, {});
      check(untagged.completed == 1 && untagged.errors.empty() &&
                !untagged.copyLimitations && bytes(Listi::Join(ext, "untagged")) == "untagged",
            "EXT copy of untagged file completes without metadata warning");

      const timespec fractional[] = {kCopyTime, kCopyTime};
      struct stat originalStat;
      const bool dated = utimensat(AT_FDCWD, image.c_str(), fractional, 0) == 0 &&
          stat(image.c_str(), &originalStat) == 0 &&
          originalStat.st_mtim.tv_sec == kCopyTime.tv_sec &&
          originalStat.st_mtim.tv_nsec == kCopyTime.tv_nsec;
      check(dated, "BFS source has a fixed fractional modification time");
      if (dated) {
        const struct {
          ExtTrial trial;
          const char *directory;
          const char *detail;
        } trials[] = {
            {ExtTrial::Reduced, "reduced", "whole-second precision"},
            {ExtTrial::TruncatedAfterProbe, "truncated-later", "published file changed"},
            {ExtTrial::Substituted, "substituted", "published file changed"},
            {ExtTrial::AlteredBytes, "altered-bytes", "Published file bytes differ"},
            {ExtTrial::AlteredTime, "altered-time", "published file changed"},
        };
        for (const auto &item : trials) {
          ExtFixture active{item.trial, Listi::Join(ext, item.directory), payload};
          const bool created = mkdir(active.destination.c_str(), 0755) == 0 &&
              stat(active.destination.c_str(), &active.directory) == 0;
          check(created, "create isolated timestamp trial directory");
          if (!created)
            continue;
          fixture = &active;
          const auto observed = Listi::Run({Listi::Action::Copy, {image}, active.destination}, {});
          fixture = nullptr;
          const auto delivered = Listi::Join(active.destination, kFinalName);
          struct stat sourceNow, finalNow;
          char sourceMime[sizeof(mime)]{};
          check(stat(image.c_str(), &sourceNow) == 0 && SameNode(originalStat, sourceNow) &&
                    sourceNow.st_mtim.tv_sec == kCopyTime.tv_sec &&
                    sourceNow.st_mtim.tv_nsec == kCopyTime.tv_nsec &&
                    sourceNow.st_mode == originalStat.st_mode && bytes(image) == payload &&
                    imageNode.GetAttrInfo("BEOS:TYPE", &info) == B_OK &&
                    info.type == B_MIME_STRING_TYPE && info.size == sizeof(mime) &&
                    imageNode.ReadAttr("BEOS:TYPE", B_MIME_STRING_TYPE, 0, sourceMime,
                                       sizeof(sourceMime)) == sizeof(sourceMime) &&
                    memcmp(sourceMime, mime, sizeof(mime)) == 0,
                "timestamp trial preserves source bytes and metadata");
          const bool probeAndSet = active.finalTimeWrites >= 2;
          bool passed;
          if (item.trial == ExtTrial::Reduced) {
            passed = probeAndSet && observed.completed == 1 && observed.errors.empty() &&
                observed.firstUnconfirmedStage.empty() && observed.copyLimitations &&
                !observed.outcomes.empty() &&
                observed.outcomes.front().detail.find(item.detail) != std::string::npos &&
                observed.outcomes.front().detail.find("source attributes were not copied") != std::string::npos &&
                bytes(delivered) == payload && stat(delivered.c_str(), &finalNow) == 0 &&
                finalNow.st_mtim.tv_sec == kCopyTime.tv_sec && finalNow.st_mtim.tv_nsec == 0;
          } else {
            const bool faultObserved = item.trial == ExtTrial::TruncatedAfterProbe || active.injected;
            passed = probeAndSet && faultObserved && observed.completed == 0 &&
                !observed.errors.empty() && observed.errors.front().find(item.detail) != std::string::npos &&
                !observed.firstUnconfirmedStage.empty() && bytes(observed.firstUnconfirmedStage) == payload;
            if (item.trial == ExtTrial::Substituted) {
              struct stat displaced;
              const auto original = Listi::Join(active.destination, "original-inode");
              passed = passed && stat(delivered.c_str(), &finalNow) == 0 &&
                  !SameNode(finalNow, active.final) && bytes(delivered) == payload &&
                  stat(original.c_str(), &displaced) == 0 && SameNode(displaced, active.final);
            } else if (item.trial == ExtTrial::AlteredBytes) {
              auto changed = payload;
              changed[0] = 'I';
              passed = passed && bytes(delivered) == changed;
            }
          }
          check(passed, item.directory);
          if (!passed) {
            std::cout << "EXT trial " << item.directory << ": final timestamp writes="
                      << active.finalTimeWrites << ", injected=" << active.injected
                      << ", completed=" << observed.completed << '\n';
            for (const auto &error : observed.errors)
              std::cout << error << '\n';
            for (const auto &outcome : observed.outcomes)
              std::cout << outcome.detail << '\n';
          }
        }
      }

      Listi::Job extMove{Listi::Action::Move, {image}, ext};
      const auto moved = Listi::Run(extMove, separate);
      check(moved.completed == 0 && !moved.errors.empty() &&
                moved.errors.front().find("BEOS:TYPE") != std::string::npos &&
                bytes(image) == payload && bytes(published) == existing &&
                imageNode.GetAttrInfo("BEOS:TYPE", &info) == B_OK,
            "EXT move refuses metadata loss without replacing or removing originals");
      for (const auto &error : moved.errors)
        std::cout << error << '\n';
      const auto removed = Listi::Run({Listi::Action::Delete, {ext}}, {});
      check(removed.completed == 1 && removed.errors.empty(), "owned EXT fixture cleaned");
    }
  }
  Listi::Job cleanup;cleanup.action=Listi::Action::Delete;cleanup.sources={base};
  auto removed=Listi::Run(cleanup,{});
  check(removed.errors.empty(),"owned fixture cleaned");
  std::cout<<checks<<" attribute checks, "<<failures<<" failures\n";
  return failures?1:0;
}
