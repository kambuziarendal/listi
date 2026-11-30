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
enum Fault { None, DestinationClaim, SourceClaim, CancelDuringDestinationClaim, CorruptDestination } fault=None;
std::string sourceArchive,destinationArchive;
bool injected=false;


const std::string payload="Listi move fault payload";
std::string readBytes(const std::string &path){std::ifstream in(path,std::ios::binary);return {std::istreambuf_iterator<char>(in),std::istreambuf_iterator<char>()};}
void clean(const std::string &p){BDirectory d(p.c_str());BEntry e;while(d.GetNextEntry(&e,false)==B_OK){struct stat s;e.GetStat(&s);if(S_ISDIR(s.st_mode)){BPath path;e.GetPath(&path);clean(path.Path());}e.Remove();}rmdir(p.c_str());}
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
  check(!injected && !result.completed && result.completedRoots.empty() && !completions &&
        !result.errors.empty() && readBytes(sourceArchive)==original && readBytes(destinationArchive)==targetBefore,
        "cross-archive Move never enters publication or cleanup");
  if (mode==DestinationClaim || mode==CorruptDestination) {
    // Exercise real I/O failures on the supported operation: edit a new sibling.
    const auto originalName=destinationArchive;
    auto edit=PrepareArchiveCopy(Job{Action::Copy,{item},target});
    edit.archiveOutputLeaf="edited-"+std::to_string(mode)+".tar";
    destinationArchive=Join(root,edit.archiveOutputLeaf);
    fault=mode;
    const auto failed=Run(edit,{});
    fault=None;
    check(injected && !failed.completed && !failed.errors.empty() && failed.completedRoots.empty() &&
          readBytes(sourceArchive)==original && readBytes(originalName)==targetBefore,
          "failed copy publication damages neither input archive");
    if (mode==DestinationClaim)
      check(access(destinationArchive.c_str(), F_OK)!=0, "ENOSPC at reserve leaves no new filename");
  }
 }
 clean(root);std::cout<<checks<<" checks, "<<failures<<" failures\n";return failures?1:0;
}
