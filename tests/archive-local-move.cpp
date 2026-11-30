// SPDX-License-Identifier: MIT
#include "ArchiveJobs.h"
#include "ArchiveVolumes.h"
#include "ArchivePasswords.h"
#include "FileClipboard.h"
#include "JobSnapshot.h"
#include "VirtualFile.h"
#include <Application.h>
#include <Node.h>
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
 BApplication app("application/x-vnd.Listi-archive-local-move-test");char pattern[]="/tmp/Listi-localmove-XXXXXX";auto made=mkdtemp(pattern);if(!made)return 2;root=made;
 mkdir((root+"/seed").c_str(),0700);std::ofstream(root+"/seed/keep")<<"retained";
 auto seed=root+"/seed/keep";
 auto local=[&](bool empty = true){auto p=root+"/local"+std::to_string(++serial);mkdir(p.c_str(),0700);mkdir((p+"/folder").c_str(),0700);if (empty) mkdir((p+"/folder/empty").c_str(),0700);std::ofstream(p+"/item")<<"payload";std::ofstream(p+"/folder/nested")<<std::string(160000,'x');return p;};
 auto output=[&]{auto p=root+"/out"+std::to_string(++serial);mkdir(p.c_str(),0700);return p;};
 try {
  for(const auto &format:WritableArchiveFormats()){
   const bool flat = format.id == "ar";
   const bool hasEmpty = !flat && format.id != "cab";
   auto input=local(hasEmpty),target=archive(format.id,{seed}),out=output();
   if (format.id == "arj" || format.id == "cab") {
     // DOS-style archives cannot represent a private directory mode.
     if (chmod((input+"/folder").c_str(),0755) ||
         (hasEmpty && chmod((input+"/folder/empty").c_str(),0755))) return 2;
   }
   if (format.id == "cab") {
     // libarchive decodes writable Cabinet files with mode 0666.
     if (chmod((input+"/item").c_str(),0666) || chmod((input+"/folder/nested").c_str(),0666)) return 2;
   }
   const std::string secondInput = input + (flat ? "/folder/nested" : "/folder");
   const auto name = Leaf(secondInput);
   auto before=fingerprint(target);
   auto result=workerRun(DecodeJob(EncodeJob(move({input+"/item",secondInput},target),0)));
   check(!result.completed && !result.errors.empty() && result.completedRoots.empty() &&
         content(input+"/item")=="payload" && exists(secondInput) && fingerprint(target)==before,
         format.id+" local-to-archive Move refuses without changing either side");
   auto copy=PrepareArchiveCopy(Job{Action::Copy,{input+"/item",secondInput},target});
   copy.archiveOutputLeaf="edited-"+format.id+format.extension;
   result=workerRun(copy);
   const auto saved=OpenArchive(Join(root,copy.archiveOutputLeaf));
   const auto item=ChildLocation(saved,"item"), second=ChildLocation(saved,name);
   check(result.completed==1 && result.errors.empty() && content(item)=="payload" &&
         content(flat ? second : ChildLocation(second,"nested"))==std::string(160000,'x') &&
         exists(input+"/item") && exists(secondInput) && fingerprint(target)==before,
         format.id+" Copy to new archive retains local inputs and original archive");
   const auto current=fingerprint(saved);
   result=workerRun(move({item,second},out));
   check(!result.completed && !result.errors.empty() && !exists(out+"/item") && fingerprint(saved)==current,
         format.id+" archive-to-local Move refuses before delivery");
   result=workerRun(Job{Action::Copy,{item,second},out});
   check(result.completed==2 && result.errors.empty() && content(out+"/item")=="payload" &&
         content(out+(flat ? "/nested" : "/folder/nested"))==std::string(160000,'x') &&
         fingerprint(saved)==current,format.id+" Copy delivers both payloads and retains the archive");
   if (hasEmpty) check(exists(out+"/folder/empty"),format.id+" empty directory restored");
  }
  auto input=local(),target=archive("zip",{seed}),out=output();
  auto fp=fingerprint(target);
  Hooks cancel;cancel.proceed=[] {return false;};
  auto r=Run(move({input+"/item"},target),cancel);
  check(r.cancelled&&!r.completed&&exists(input+"/item")&&fingerprint(target)==fp,"early cancel preserves both sides");
  // Source preflight refuses metadata and special nodes that cannot survive packing.
  input=local();target=archive("zip",{seed});auto before=fingerprint(target);
  symlink("item",(input+"/link").c_str());r=Run(move({input+"/link"},target),{});check(!r.completed&&!r.errors.empty()&&fingerprint(target)==before,"symlink source refused without mutation");
  if(!link((input+"/item").c_str(),(input+"/hard").c_str())) {r=Run(move({input+"/item"},target),{});check(!r.completed&&!r.errors.empty()&&exists(input+"/item"),"hard-linked source refused");unlink((input+"/hard").c_str());}
  else std::cout<<"NOTE native volume does not support hard links; refusal branch unqualified on this volume"<<std::endl;
  BNode node((input+"/item").c_str());node.WriteAttr("test:valuable",B_STRING_TYPE,0,"kept",5);r=Run(move({input+"/item"},target),{});check(!r.completed&&!r.errors.empty()&&fingerprint(target)==before&&exists(input+"/item"),"BFS attributes never discarded by move");node.RemoveAttr("test:valuable");
  check(rejects([&]{move({root},target);}),"source cannot contain destination archive");
  std::ofstream(input+"/self")<<"self-contained";auto self=PrepareArchiveJob(false,{input+"/self"});SetArchiveDestination(self,root,"self");check(Run(self,{}).completed==1&&rejects([&]{move({ChildLocation(OpenArchive(self.destination),"self")},root);}),"archive cannot overwrite itself with a member");
  check(rejects([&]{move({input+"/folder",input+"/folder/nested"},target);}),"overlapping local selections rejected");
  auto queued=local();auto stale=move({queued+"/item"},target);rename((queued+"/item").c_str(),(queued+"/old").c_str());std::ofstream(queued+"/item")<<"replacement";
  r=Run(stale,{});check(!r.completed&&!r.errors.empty()&&content(queued+"/item")=="replacement","queued local source replacement is never removed");
  // Both clipboard directions use the existing lease and completion rules.
  BClipboard clipboard("Listi-local-archive-cut-test",false);PutFileClipboard({input+"/item"},true,&clipboard);auto paste=PrepareFilePaste(target,&clipboard);
  check(!paste.lease.empty()&&!paste.archiveCut&&paste.jobs.size()==1&&paste.jobs[0].action==Action::MoveArchive,"local cut into archive reserves clipboard");
  check(rejects([&]{PrepareFilePaste(target,&clipboard);}),"pending local archive paste cannot duplicate");FinishFilePaste(paste,{},&clipboard);paste=PrepareFilePaste(target,&clipboard);
  r=Run(paste.jobs[0],{});FinishFilePaste(paste,r.completed==1?std::vector<std::string>{input+"/item"}:std::vector<std::string>{},&clipboard);
  clipboard.Lock(); BMessage empty(*clipboard.Data()); clipboard.Unlock();
  check(!r.completed && !r.errors.empty() && !ReadFileClipboard(empty).empty(),"refused local move retains cut reference");
  auto member=ChildLocation(target,"keep");PutFileClipboard({member},true,&clipboard);out=output();
  struct stat shown;
  check(stat(out.c_str(), &shown) == 0, "observe clipboard destination folder");
  const NodeIdentity shownFolder{int32_t(shown.st_dev), int64_t(shown.st_ino)};
  const auto held = out + "-held";
  check(rename(out.c_str(), held.c_str()) == 0 && mkdir(out.c_str(),0700) == 0 &&
        rejects([&]{PrepareFilePaste(out,&clipboard,{},shownFolder);}) &&
        exists(member) && !exists(out+"/item") && !exists(held+"/item"),
        "archive Cut refuses stale destination before reserving clipboard or moving bytes");
  paste=PrepareFilePaste(out,&clipboard);check(paste.archiveCut&&!paste.lease.empty(),"archive cut into local folder reserves clipboard");FinishFilePaste(paste,{},&clipboard);paste=PrepareFilePaste(out,&clipboard);
  r=Run(paste.jobs[0],{});FinishFilePaste(paste,{},&clipboard);check(!r.completed && !r.errors.empty() && !exists(out+"/keep") && exists(member),"refused archive-to-local move retains archive selection");
 }catch(const std::exception&e){check(false,std::string("unexpected: ")+e.what());}
 clean(root);std::cout<<checks<<" checks, "<<failures<<" failed"<<std::endl;return failures?1:0;
}
