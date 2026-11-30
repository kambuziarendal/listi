// SPDX-License-Identifier: MIT
#include "ArchiveJobs.h"
#include "VirtualFile.h"
#include <Application.h>
#include <Directory.h>
#include <Entry.h>
#include <Path.h>
#include <cerrno>
#include <cstdarg>
#include <cstring>
#include <fcntl.h>
#include <fstream>
#include <iostream>
#include <sys/stat.h>
#include <unistd.h>
using namespace Listi;
namespace {
enum Fault { None, ClaimDestination } fault=None;
std::string sourceArchive;
bool injected=false;
struct stat claimParent{};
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
  struct stat actualParent;
  if (fault == ClaimDestination && !injected && !strcmp(leaf, "item") &&
      (flags & O_EXCL) && !fstat(parent, &actualParent) &&
      actualParent.st_dev == claimParent.st_dev && actualParent.st_ino == claimParent.st_ino) {
    const int other = __real_openat(parent, leaf, O_WRONLY | O_CREAT | O_EXCL, 0600);
    if (other >= 0) {
      injected = write(other, "other", 5) == 5;
      close(other);
    }
  }
  return __real_openat(parent, leaf, flags, mode);
}
int main(){
 BApplication app("application/x-vnd.Listi-archive-local-fault-test");char pattern[]="/tmp/Listi-local-fault-XXXXXX";auto made=mkdtemp(pattern);if(!made)return 2;std::string root=made;
 mkdir((root+"/in").c_str(),0700);std::ofstream(root+"/in/item")<<payload;std::ofstream(root+"/in/keep")<<"keep";
 int checks=0,failures=0;auto check=[&](bool ok,const std::string&label){++checks;failures+=!ok;std::cout<<(ok?"PASS ":"FAIL ")<<label<<std::endl;};
 auto archive=PrepareArchiveJob(false,{root+"/in/item",root+"/in/keep"});
 archive.archiveFormat="zip";SetArchiveDestination(archive,root,"source.zip");
 if(Run(archive,{}).completed!=1)return 2;
 sourceArchive=archive.destination;
 const auto original=readBytes(sourceArchive), url=OpenArchive(sourceArchive);
 const auto member=ChildLocation(url,"item"), out=Join(root,"out");
 if(mkdir(out.c_str(),0700) || stat(out.c_str(),&claimParent))return 2;
 fault=ClaimDestination;
 auto result=Run(PrepareArchiveMove(Job{Action::Move,{member},out}),{});
 check(!injected && !result.errors.empty() && !result.completed && result.completedRoots.empty() &&
       readBytes(sourceArchive)==original && access(Join(out,"item").c_str(),F_OK)!=0,
       "Move from an archive is refused before any local publication attempt");
 result=Run(Job{Action::Copy,{member},out},{});
 fault=None;
 check(injected && !result.completed && !result.errors.empty() && readBytes(Join(out,"item"))=="other" &&
       readBytes(sourceArchive)==original, "Copy never replaces a late local arrival or removes the source archive");
 clean(root);std::cout<<checks<<" checks, "<<failures<<" failures"<<std::endl;return failures?1:0;
}
