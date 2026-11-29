// SPDX-License-Identifier: MIT
#include "ArchiveJobs.h"
#include "VirtualFile.h"
#include <Application.h>
#include <Directory.h>
#include <Entry.h>
#include <Path.h>
#include <cerrno>
#include <cstdarg>
#include <fcntl.h>
#include <fstream>
#include <iostream>
#include <sys/stat.h>
#include <unistd.h>
using namespace Listi;
namespace {
enum Fault { None, DestinationClaim, SourceClaim, CancelDuringDestinationClaim, CorruptDestination, MismatchedReceipt } fault=None;
std::string sourceArchive,destinationArchive;
bool injected=false;


const std::string payload="Listi move fault payload";
std::string readBytes(const std::string &path){std::ifstream in(path,std::ios::binary);return {std::istreambuf_iterator<char>(in),std::istreambuf_iterator<char>()};}
void clean(const std::string &p){BDirectory d(p.c_str());BEntry e;while(d.GetNextEntry(&e,false)==B_OK){struct stat s;e.GetStat(&s);if(S_ISDIR(s.st_mode)){BPath path;e.GetPath(&path);clean(path.Path());}e.Remove();}rmdir(p.c_str());}
std::string reportedCopy(const Result &result, const std::string &publicPath, const std::string &expected) {
  const std::string prefix = "Inspect the previous archive at ";
  for (const auto &error : result.errors) {
    const auto start = error.find(prefix);
    if (start == std::string::npos) continue;
    const auto path = start + prefix.size();
    const auto end = error.find(" and verified output at ", path);
    if (end == std::string::npos) continue;
    const auto previous = error.substr(path, end - path);
    if (Leaf(previous) == Leaf(publicPath) && readBytes(previous) == expected)
      return previous;
  }
  return {};
}
}
extern "C" int __real_openat(int, const char *, int, ...);
extern "C" int __wrap_openat(int parent, const char *leaf, int flags, ...) {
  if (!(flags & O_CREAT))
    return __real_openat(parent, leaf, flags);
  va_list args;
  va_start(args, flags);
  int mode = va_arg(args, int);
  va_end(args);
  // Simulate the queue receiving Cancel after capture of the old archive,
  // before the replacement exists at its final name. Allow the actual open.
  if (!injected && fault == CancelDuringDestinationClaim && (flags & O_EXCL) &&
      Leaf(destinationArchive) == leaf)
    injected = true;
  if (!injected && (flags & O_EXCL) &&
      ((fault == DestinationClaim && Leaf(destinationArchive) == leaf) ||
       (fault == SourceClaim && Leaf(sourceArchive) == leaf))) {
    injected = true;
    errno = fault == DestinationClaim ? ENOSPC : EIO;
    return -1;
  }
  return __real_openat(parent, leaf, flags, mode);
}
extern "C" int __real_fsync(int);
extern "C" int __wrap_fsync(int fd) {
  struct stat opened, named;
  if (fault == CorruptDestination && !injected && !fstat(fd, &opened) &&
      !lstat(destinationArchive.c_str(), &named) && opened.st_dev == named.st_dev &&
      opened.st_ino == named.st_ino) {
    const auto offset = readBytes(destinationArchive).find(payload);
    if (offset != std::string::npos)
      injected = pwrite(fd, "X", 1, offset) == 1;
  }
  return __real_fsync(fd);
}
// A metadata-only revision after final verification has identical member
// bytes but must not be accepted as the writer's receipt.
extern "C" int __real_unlinkat(int, const char *, int);
extern "C" int __wrap_unlinkat(int parent, const char *name, int flags) {
  const int status = __real_unlinkat(parent, name, flags);
  if (!status && !flags && fault == MismatchedReceipt && !injected &&
      Leaf(destinationArchive) == name) {
    struct stat published;
    if (!lstat(destinationArchive.c_str(), &published)) {
      timespec times[] = {published.st_atim, published.st_mtim};
      times[1].tv_sec += 2;
      injected = !utimensat(AT_FDCWD, destinationArchive.c_str(), times, 0);
    }
  }
  return status;
}
int main(){
 BApplication app("application/x-vnd.Listi-archive-move-fault-test");char pattern[]="/tmp/Listi-move-fault-XXXXXX";auto made=mkdtemp(pattern);if(!made)return 2;std::string root=made;
 mkdir((root+"/in").c_str(),0700);std::ofstream(root+"/in/item")<<payload;std::ofstream(root+"/in/keep")<<"keep";
 int checks=0,failures=0;auto check=[&](bool ok,const std::string&label){++checks;failures+=!ok;std::cout<<(ok?"PASS ":"FAIL ")<<label<<std::endl;};
 for(auto mode:{DestinationClaim,SourceClaim,CorruptDestination,CancelDuringDestinationClaim}){
  fault=None;injected=false;
  auto s=PrepareArchiveJob(false,{root+"/in/item",root+"/in/keep"});s.archiveFormat="zip";SetArchiveDestination(s,root,"source"+std::to_string(mode));
  auto d=PrepareArchiveJob(false,{root+"/in/keep"});d.archiveFormat="tar";SetArchiveDestination(d,root,"dest"+std::to_string(mode));
  if(Run(s,{}).completed!=1||Run(d,{}).completed!=1)return 2;
  sourceArchive=s.destination;destinationArchive=d.destination;
  auto source=OpenArchive(sourceArchive),target=OpenArchive(destinationArchive),item=ChildLocation(source,"item");
  auto original=readBytes(sourceArchive),targetBefore=readBytes(destinationArchive);
  auto job=PrepareArchiveMove(Job{Action::Move,{item},target});fault=mode;int completions=0;
  Hooks hooks;hooks.fileDone=[&](const std::string&,const std::string&){++completions;};if (mode == CancelDuringDestinationClaim)
    hooks.proceed = [] { return !injected; };
  auto result=Run(job,hooks);fault=None;
  if (mode == CancelDuringDestinationClaim) {
    std::string copied;
    ReadFile(ChildLocation(OpenArchive(destinationArchive), "item"),
             [&](const char *data, size_t n) { copied.append(data, n); });
    check(injected && result.cancelled && !result.completed && !completions &&
              copied == payload && readBytes(sourceArchive) == original,
          "cancel during destination claim finishes a readable archive and never removes the source");
    continue;
  }
  check(injected&&!result.errors.empty()&&!result.completed&&result.completedRoots.empty()&&!completions,"fault "+std::to_string(mode)+" never reports successful move");
  check(mode == SourceClaim ? !reportedCopy(result, sourceArchive, original).empty() : readBytes(sourceArchive)==original,"fault "+std::to_string(mode)+" retains source archive bytes exactly");
  if(mode==DestinationClaim)check(!reportedCopy(result, destinationArchive, targetBefore).empty(),"destination publication ENOSPC keeps prior archive");
  if(mode==SourceClaim)check(readBytes(destinationArchive).find(payload) != std::string::npos,"source publication failure retains committed destination copy");
  if (mode == CorruptDestination) {
    check(!reportedCopy(result, destinationArchive, targetBefore).empty() && readBytes(destinationArchive).find("X" + payload.substr(1)) != std::string::npos,
          "damaged published destination detected before source cleanup");
  }
 }
 for (const bool localSource : {false, true}) {
   fault = None;
   injected = false;
   auto dest = PrepareArchiveJob(false, {root + "/in/keep"});
   dest.archiveFormat = localSource ? "tar" : "ar";
   SetArchiveDestination(dest, root, localSource ? "receipt-local" : "receipt-archive");
   if (Run(dest, {}).completed != 1) return 2;
   destinationArchive = dest.destination;
   const auto source = localSource ? root + "/in/item"
                                  : ChildLocation(OpenArchive(sourceArchive), "item");
   const auto original = readBytes(sourceArchive);
   const auto job = PrepareArchiveMove(Job{Action::Move, {source}, OpenArchive(destinationArchive)});
   fault = MismatchedReceipt;
   auto result = Run(job, {});
   fault = None;
   check(injected && !result.errors.empty() && !result.completed && result.completedRoots.empty(),
         "mismatched writer receipt prevents move completion");
   std::string kept, copied;
   ReadFile(source, [&](const char *data, size_t n) { kept.append(data, n); });
   ReadFile(ChildLocation(OpenArchive(destinationArchive), "item"),
            [&](const char *data, size_t n) { copied.append(data, n); });
   check(kept == payload && copied == payload && readBytes(sourceArchive) == original,
         "identical destination member does not authorize source cleanup");
 }
 clean(root);std::cout<<checks<<" checks, "<<failures<<" failures\n";return failures?1:0;
}
