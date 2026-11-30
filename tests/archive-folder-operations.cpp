// SPDX-License-Identifier: MIT
#include "ArchiveJobs.h"
#include "JobSnapshot.h"
#include "VirtualFile.h"
#include <Application.h>
#include <Directory.h>
#include <Entry.h>
#include <Path.h>
#include <fcntl.h>
#include <fstream>
#include <iostream>
#include <sys/stat.h>
#include <unistd.h>
using namespace Listi;
std::string content(const std::string&p){std::string s;ReadFile(p,[&](const char*b,size_t n){s.append(b,n);});return s;}
void clean(const std::string&p){BDirectory d(p.c_str());BEntry e;while(d.GetNextEntry(&e,false)==B_OK){struct stat s;e.GetStat(&s);if(S_ISDIR(s.st_mode)){BPath path;e.GetPath(&path);clean(path.Path());}e.Remove();}rmdir(p.c_str());}
int main(){
 BApplication app("application/x-vnd.Listi-archive-folders-test");
 char pattern[]="/tmp/Listi-archive-folders-XXXXXX";auto made=mkdtemp(pattern);if(!made)return 2;std::string root=made;
 mkdir((root+"/in").c_str(),0700);std::ofstream(root+"/in/original.txt")<<"retained";std::ofstream(root+"/in/new.txt")<<"added";
 int checks=0,failures=0;auto check=[&](bool ok,const std::string&label){++checks;failures+=!ok;std::cout<<(ok?"PASS ":"FAIL ")<<label<<std::endl;};
 for(const auto &format:WritableArchiveFormats()){
  std::cout<<"FORMAT "<<format.id<<std::endl;
  std::vector<std::string> sources{root+"/in/original.txt"};
  if (format.id=="ar") {
   struct timespec epoch[2]{};
   check(utimensat(AT_FDCWD,sources.front().c_str(),epoch,0)==0,"prepare epoch ar member");
  }
  if(format.id=="cab"){
   mkdir((root+"/in/new-folder").c_str(),0700);
   std::ofstream(root+"/in/new-folder/keep.txt")<<"seed";
   sources.push_back(root+"/in/new-folder");
  }
  if (format.id!="ar") utimensat(AT_FDCWD,sources.front().c_str(),nullptr,0);
  auto create=PrepareArchiveJob(false,sources);create.archiveFormat=format.id;SetArchiveDestination(create,root,"archive"+format.extension);
  auto result=Run(create,{});check(result.completed==1&&result.errors.empty(),format.id+" create");if(!result.errors.empty()){std::cerr<<result.errors[0]<<std::endl;continue;}
  try {
   std::string archive = create.destination;
   std::string url = OpenArchive(archive);
   check(PrepareArchiveEditTarget(archive).archiveFormat == format.id,
         format.id + " detected from container, not file suffix");
   int revision = 0;
   auto member = [&](const char *path) {
     return ChildLocation(url, path);
   };
   auto save = [&](Job job) {
     const auto original = content(archive);
     job.archiveOutputLeaf = format.id + "-rev" + std::to_string(++revision) + format.extension;
     auto saved = Run(DecodeJob(EncodeJob(job, 0)), {});
     check(content(archive) == original, format.id + " retains prior revision " + std::to_string(revision));
     if (saved.completed == 1) {
       archive = Join(root, job.archiveOutputLeaf);
       url = OpenArchive(archive);
     }
     return saved;
   };
   if (format.id == "ar") {
     result = save(PrepareArchiveCopy(Job{Action::Copy,{root+"/in/new.txt"},url}));
     check(result.completed == 1 && content(member("new.txt")) == "added", "ar adds a file");
     result = save(PrepareArchiveMutation(Job{Action::Rename,{member("new.txt")},member("renamed.txt")}));
     check(result.completed == 1 && content(member("renamed.txt")) == "added", "ar renames a member");
     result = save(PrepareArchiveMutation(Job{Action::Delete,{member("renamed.txt")},""}));
     FileEntry entry;
     check(result.completed == 1 && !StatFile(member("renamed.txt"),entry) &&
           content(member("original.txt")) == "retained", "ar delete preserves original member");
     check(StatFile(member("original.txt"),entry) && entry.modified == 0,
           "ar preserves explicit epoch timestamp after edits");
     continue;
   }
   auto folder = [&] { return member("new-folder"); };
   auto nested = [&](const char *name) { return ChildLocation(folder(), name); };
   FileEntry entry;
   result = save(PrepareArchiveMutation(Job{Action::MakeDirectory,{},format.id=="cab"?member("empty"):folder()}));
   if (format.id=="cab")
     check(!result.errors.empty() && !StatFile(member("empty"),entry), "cab refuses unrepresentable empty directory");
   else
     check(result.completed==1 && StatFile(folder(),entry) && entry.directory, format.id+" create internal folder");
   result = save(PrepareArchiveCopy(Job{Action::Copy,{root+"/in/new.txt"},folder()}));
   check(result.completed==1 && content(nested("new.txt"))=="added", format.id+" copy into internal folder");
   result = save(PrepareArchiveMutation(Job{Action::Rename,{nested("new.txt")},nested("renamed.txt")}));
   check(result.completed==1 && !StatFile(nested("new.txt"),entry) && content(nested("renamed.txt"))=="added",
         format.id+" rename internal file");
   result = save(PrepareArchiveMutation(Job{Action::Move,{nested("renamed.txt")},url}));
   check(result.completed==1 && !StatFile(nested("renamed.txt"),entry) && content(member("renamed.txt"))=="added",
         format.id+" move within the edited copy");
   result = save(PrepareArchiveCopy(Job{Action::Copy,{member("renamed.txt")},folder()}));
   check(result.completed==1 && content(member("renamed.txt"))=="added" && content(nested("renamed.txt"))=="added",
         format.id+" copy within the edited copy");
   result = save(PrepareArchiveMutation(Job{Action::Delete,{member("renamed.txt")},""}));
   check(result.completed==1 && !StatFile(member("renamed.txt"),entry) && content(nested("renamed.txt"))=="added" &&
         content(member("original.txt"))=="retained", format.id+" delete selected entry only");
   check(PrepareArchiveEditTarget(archive).archiveFormat==format.id,format.id+" format and compression wrapper preserved");
   result = save(PrepareArchiveMutation(Job{Action::Rename,{nested("renamed.txt")},member("original.txt")}));
   check(!result.errors.empty() && !result.completed && content(nested("renamed.txt"))=="added" &&
         content(member("original.txt"))=="retained", format.id+" rename conflict preserves both entries");
  }catch(const std::exception&e){check(false,format.id+" exception: "+e.what());}
 }
 clean(root);std::cout<<checks<<" checks, "<<failures<<" failures\n";return failures?1:0;
}
