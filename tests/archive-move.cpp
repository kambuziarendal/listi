// SPDX-License-Identifier: MIT
#include "ArchiveJobs.h"
#include "ArchiveVolumes.h"
#include "ArchivePasswords.h"
#include "FileClipboard.h"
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
#include <pthread.h>
using namespace Listi;
namespace {
int checks=0, failures=0;
void check(bool ok,const std::string &label){++checks;failures+=!ok;std::cout<<(ok?"PASS ":"FAIL ")<<label<<std::endl;}
std::string content(const std::string &p){std::string s;ReadFile(p,[&](const char*b,size_t n){s.append(b,n);});return s;}
bool exists(const std::string &p){FileEntry e;return StatFile(p,e);}
void clean(const std::string &p){BDirectory d(p.c_str());BEntry e;while(d.GetNextEntry(&e,false)==B_OK){struct stat s;e.GetStat(&s);if(S_ISDIR(s.st_mode)){BPath path;e.GetPath(&path);clean(path.Path());}e.Remove();}rmdir(p.c_str());}
std::string root;int serial=0;
std::string archive(const std::string &format,const std::vector<std::string> &sources, bool encrypted=false){
 auto create=PrepareArchiveJob(false,sources);create.archiveFormat=format;SetArchiveDestination(create,root,"a"+std::to_string(++serial));
 if(encrypted){create.archiveEncryptNames=format=="7z";create.archivePasswordToken=HoldArchiveCreationPassword(std::make_shared<ArchiveSecret>("Listi-move-test"));}
 auto result=Run(create,{});if(result.completed!=1||!result.errors.empty())throw std::runtime_error("Create fixture: "+(result.errors.empty()?"no completion":result.errors.front()));
 return OpenArchive(create.destination);
}
Job move(const std::vector<std::string>&sources,const std::string&dest){return PrepareArchiveMove(Job{Action::Move,sources,dest});}
Result workerRun(const Job &job) {
 struct Work {const Job &job;Result result;} work{job,{}};
 pthread_attr_t attributes;pthread_attr_init(&attributes);pthread_attr_setstacksize(&attributes,262144);
 pthread_t thread;int status=pthread_create(&thread,&attributes,[](void *p)->void*{auto &w=*static_cast<Work*>(p);w.result=Run(w.job,{});return nullptr;},&work);
 pthread_attr_destroy(&attributes);if(status)throw std::runtime_error("Cannot start native worker test");pthread_join(thread,nullptr);return work.result;
}
std::string fingerprint(const std::string &url){return FindArchiveVolumes(ParseLocation(url).archive).Fingerprint();}
template<class F>bool rejects(F f){try{f();return false;}catch(const std::exception&){return true;}}
}
int main(){
 BApplication app("application/x-vnd.Listi-archive-move-test");char pattern[]="/tmp/Listi-move-XXXXXX";auto made=mkdtemp(pattern);if(!made)return 2;root=made;
 mkdir((root+"/in").c_str(),0700);mkdir((root+"/in/folder").c_str(),0700);mkdir((root+"/in/folder/empty").c_str(),0700);
 std::ofstream(root+"/in/keep")<<"retained";std::ofstream(root+"/in/item")<<"payload";std::ofstream(root+"/in/folder/nested")<<std::string(160000,'x');
 const auto input=root+"/in/";
 try {
  mkdir((input+"packed").c_str(),0700);
  const std::string nestedPayload(160000, 'x');
  std::ofstream(input+"packed/nested") << nestedPayload;
  // The positive TAR→ZIP fixtures use whole-second times representable by both.
  const timespec stamp[2]={{1700000000,0},{1700000000,0}};
  for(const auto &path:{input+"item",input+"folder/nested",input+"folder/empty",input+"folder"})
    if (utimensat(AT_FDCWD,path.c_str(),stamp,0)) return 2;
  for(const auto &format:WritableArchiveFormats()){
   const bool flat = format.id == "ar";
   const bool hasEmpty = !flat && format.id != "cab";
   // ar only stores regular files. CAB stores directories through file paths.
   const auto secondInput = input + (flat ? "folder/nested" : hasEmpty ? "folder" : "packed");
   const auto name = Leaf(secondInput);
   auto source = archive(format.id, {input+"keep", input+"item", secondInput});
   auto target = archive("zip", {input+"keep"});
   auto item = ChildLocation(source, "item"), second = ChildLocation(source, name);
   auto beforeSource = fingerprint(source), beforeTarget = fingerprint(target);
   auto result = workerRun(DecodeJob(EncodeJob(move({item, second}, target), 0)));
   check(!result.completed && !result.errors.empty() && result.completedRoots.empty() &&
         fingerprint(source) == beforeSource && fingerprint(target) == beforeTarget,
         format.id+" cross-archive Move refuses without changing either archive");
   auto copy = PrepareArchiveCopy(Job{Action::Copy,{item, second},target});
   copy.archiveOutputLeaf = format.id + "-edited.zip";
   result = workerRun(copy);
   const auto saved = OpenArchive(Join(root,copy.archiveOutputLeaf));
   auto copied = ChildLocation(saved, name);
   check(result.completed==1 && result.errors.empty() && content(ChildLocation(saved,"item"))=="payload" &&
         content(flat ? copied : ChildLocation(copied,"nested"))==nestedPayload &&
         fingerprint(source)==beforeSource && fingerprint(target)==beforeTarget, format.id+" Copy writes only the new archive");
   if(hasEmpty) check(exists(ChildLocation(copied,"empty")),format.id+" empty directory preserved in new archive");
  }
  auto s=archive("zip",{input+"keep",input+"item",input+"folder"});
  auto d=archive("tgz",{input+"keep"});
  auto item=ChildLocation(s,"item");
  auto sb=fingerprint(s),db=fingerprint(d);
  Hooks cancel;cancel.proceed=[] {return false;};
  auto r=Run(move({item},d),cancel);
  check(r.cancelled&&!r.completed&&fingerprint(s)==sb&&fingerprint(d)==db,"cancel before copying preserves both archives");
  // Preflight rejects destructive ambiguities and unsupported endpoints.
  auto folder=ChildLocation(s,"folder");
  check(rejects([&]{move({folder,ChildLocation(folder,"nested")},d);}),"overlapping selection rejected");
  check(rejects([&]{move({s},d);}),"archive root cannot be moved");
  check(move({item},root).action==Action::MoveArchive,"archive cut to local folder prepares verified move");
  check(move({input+"item"},d).action==Action::MoveArchive,"local source prepares verified archive move");
  check(rejects([&]{move({folder},ChildLocation(folder,"empty"));}),"same-archive self descendant rejected");
  const auto alias=root+"/alias.zip";link(ParseLocation(s).archive.c_str(),alias.c_str());
  check(rejects([&]{move({item},OpenArchive(alias));}),"hardlinked archive aliases rejected");unlink(alias.c_str());
  // Clipboard lifecycle: pending, cancel, retry, success, and newer selection.
  BClipboard clipboard("Listi-archive-move-test",true);
  auto csrc=archive("zip",{input+"keep",input+"item",input+"folder"});auto cdst=archive("tgz",{input+"keep"});auto ci=ChildLocation(csrc,"item");
  PutPathsAsText({"previous contents"}, &clipboard);
  std::string deep = csrc;
  for (int level = 0; level < 9; ++level)
    deep = ChildLocation(deep, std::string(240, 'd'));
  std::vector<std::string> largeSelection;
  for (size_t i = 0; i < kFileSelectionLimit; ++i)
    largeSelection.push_back(ChildLocation(deep, std::to_string(i)));
  check(rejects([&] { PutFileClipboard(largeSelection, false, &clipboard); }) &&
        ReadClipboardText(&clipboard) == "previous contents",
        "oversized archive Copy leaves the previous clipboard intact");
  PutFileClipboard({ci},true,&clipboard);auto paste=PrepareFilePaste(cdst,&clipboard);
  check(paste.archiveCut&&!paste.lease.empty()&&paste.jobs.size()==1&&paste.jobs[0].action==Action::MoveArchive,"archive Cut prepares leased move job");
  check(rejects([&]{PrepareFilePaste(cdst,&clipboard);}),"duplicate pending paste refused");
  FinishFilePaste(paste,{},&clipboard);paste=PrepareFilePaste(cdst,&clipboard);
  check(!paste.lease.empty(),"cancel confirmation releases clipboard lease for retry");
  r=Run(paste.jobs[0],{});std::vector<std::string> moved;for(auto &entry:r.completedRoots)moved.push_back(entry.first);FinishFilePaste(paste,moved,&clipboard);
  check(!r.completed && !r.errors.empty() && exists(ci), "refused archive Move keeps the source");
  auto retry=PrepareFilePaste(cdst,&clipboard);
  check(!retry.lease.empty(),"refused move releases Cut selection for retry");
  FinishFilePaste(retry,{},&clipboard);
  auto cf=ChildLocation(csrc,"folder");PutFileClipboard({cf},true,&clipboard);paste=PrepareFilePaste(cdst,&clipboard);
  PutFileClipboard({input+"keep"},false,&clipboard);FinishFilePaste(paste,{cf},&clipboard);
  auto newer=PrepareFilePaste(root,&clipboard);check(newer.jobs.size()==1&&!newer.archiveCut&&newer.lease.empty()&&content(newer.jobs[0].sources[0])=="retained","late completion preserves newer clipboard selection");
  PutFileClipboard({cf},true,&clipboard);
  check(rejects([&]{PrepareFilePaste(ChildLocation(ChildLocation(csrc,"folder"),"empty"),&clipboard);}),"clipboard same-archive descendant refused before lease");
  auto ck=ChildLocation(csrc,"keep");PutFileClipboard({ck},true,&clipboard);
  paste=PrepareFilePaste(cf,&clipboard);
  check(paste.archiveCut && !paste.lease.empty() && paste.jobs[0].action==Action::EditArchive,
        "same-archive Cut prepares Save As rather than a destructive Move");
  FinishFilePaste(paste,{},&clipboard);
  paste=PrepareFilePaste(cf,&clipboard);
  auto reorganize=paste.jobs[0];
  reorganize.archiveOutputLeaf="reorganized.zip";
  r=Run(reorganize,{});
  FinishFilePaste(paste,{},&clipboard);
  const auto reorganized=OpenArchive(Join(root,reorganize.archiveOutputLeaf));
  check(r.completed==1 && r.errors.empty() && exists(ck) && !exists(ChildLocation(cf,"keep")) &&
        !exists(ChildLocation(reorganized,"keep")) &&
        content(ChildLocation(ChildLocation(reorganized,"folder"),"keep"))=="retained",
        "same-archive Cut changes member placement only in the saved copy");
  retry=PrepareFilePaste(cf,&clipboard);
  check(retry.archiveCut && !retry.lease.empty(),"saving a copy did not consume the original Cut selection");
  FinishFilePaste(retry,{},&clipboard);
  PutFileClipboard({cf},true,&clipboard);
  const auto srcPath=ParseLocation(csrc).archive;
  const auto alternative=archive("zip",{input+"keep",input+"folder"});
  check(!rename(ParseLocation(alternative).archive.c_str(),srcPath.c_str()),"externally substitute cut archive");
  check(rejects([&]{PrepareFilePaste(cdst,&clipboard);}),"archive changed since Cut is rejected");
  PutFileClipboard({cf},false,&clipboard);paste=PrepareFilePaste(cdst,&clipboard);
  auto copy=paste.jobs[0];copy.archiveOutputLeaf="clipboard-edited.tgz";
  r=Run(copy,{});
  check(r.completed==1&&exists(cf)&&exists(ChildLocation(OpenArchive(Join(root,copy.archiveOutputLeaf)),"folder"))&&
        !exists(ChildLocation(cdst,"folder")), "ordinary archive Copy retains both input archives");
 }catch(const std::exception &e){check(false,std::string("unexpected exception: ")+e.what());}

 clean(root);std::cout<<checks<<" checks, "<<failures<<" failures\n";return failures?1:0;
}
