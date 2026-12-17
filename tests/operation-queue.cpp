// SPDX-License-Identifier: MIT
#include "OperationQueue.h"
#include "UnavailableVolume.h"
#include "ArchiveJobs.h"
#include "ArchivePasswords.h"
#include "BulkRename.h"
#include "JobSnapshot.h"
#include "VirtualFile.h"
#include <Application.h>
#include <Autolock.h>
#include <Button.h>
#include <ColumnTypes.h>
#include <ColumnListView.h>
#include <CheckBox.h>
#include <Window.h>
#include <StringView.h>
#include <StatusBar.h>
#include <ListView.h>
#include <StringItem.h>
#include <MenuField.h>
#include <MenuBar.h>
#include <MenuItem.h>
#include <Menu.h>
#include <MessageQueue.h>
#include <TextView.h>
#include <LayoutBuilder.h>
#include <Directory.h>
#include <Entry.h>
#include <Path.h>
#include <algorithm>
#include <atomic>
#include <cstdlib>
#include <cstring>
#include <dirent.h>
#include <fcntl.h>
#include <fstream>
#include <iostream>
#include <set>
#include <sys/stat.h>
#include <unistd.h>
#include <private/interface/WindowStack.h>
using namespace Listi;
std::atomic<int> completionBeeps{0};
extern "C" status_t __wrap__Z4beepv() {
  ++completionBeeps;
  return B_ERROR; // No audio device must not affect delivery.
}
std::atomic<int> failedWakes{0};
std::atomic<int> rootDirectoryOpens{0};
std::string measuredFolder;
extern "C" DIR *__real_opendir(const char *);
extern "C" DIR *__wrap_opendir(const char *path) {
  if (measuredFolder == path)
    ++rootDirectoryOpens;
  return __real_opendir(path);
}
extern "C" status_t __real__ZNK10BMessenger11SendMessageEP8BMessageP8BHandlerl(const BMessenger*,BMessage*,BHandler*,bigtime_t);
extern "C" status_t __wrap__ZNK10BMessenger11SendMessageEP8BMessageP8BHandlerl(const BMessenger* self,BMessage* m,BHandler* reply,bigtime_t timeout){
 if(m->what==kQueueWake&&failedWakes.load()>0){--failedWakes;return B_TIMED_OUT;}
 return __real__ZNK10BMessenger11SendMessageEP8BMessageP8BHandlerl(self,m,reply,timeout);
}
class QueueWindow:public BWindow {
public:
 OperationQueue *queue=nullptr;bool hold=true, copySound=false;std::vector<BMessage> completed;
 std::vector<BMessage> conflicts;
 QueueWindow():BWindow(BRect(10,10,910,300),"Queue regression",B_TITLED_WINDOW,0){
  queue=new OperationQueue(BMessenger(this));BLayoutBuilder::Group<>(this,B_VERTICAL).Add(queue->View());queue->Start();
 }
 ~QueueWindow(){delete queue;}
 int deactivations = 0;
 void DispatchMessage(BMessage *message, BHandler *target) override {
   bool active;
   if (target != this || message->what != B_WINDOW_ACTIVATED ||
       message->FindBool("active", &active) != B_OK) {
     BWindow::DispatchMessage(message, target);
     return;
   }
   // BWindow drains pending activations and calls WindowActivated only for
   // a net change. Keep BMessageQueue's recursive lock through that drain
   // so no new loss can be merged between observation and dispatch.
   auto *pending = MessageQueue();
   if (!pending->Lock()) {
     std::cerr << "Cannot observe browser activation queue" << std::endl;
     std::abort();
   }
   if (!active) ++deactivations;
   for (int32 i = 0; auto *next = pending->FindMessage(B_WINDOW_ACTIVATED, i); ++i) {
     if (next->FindBool("active", &active) == B_OK && !active)
       ++deactivations;
   }
   BWindow::DispatchMessage(message, target);
   pending->Unlock();
 }
 void MessageReceived(BMessage*m) override {
  if(m->what==kQueueWake){
   if(hold)return;
   for(auto &event:queue->TakeEvents(copySound)){
    queue->PresentEvent(event);
    if(event.what==kJobDone)completed.push_back(event);
    if(event.what==kConflict)conflicts.push_back(event);
   }
  }else BWindow::MessageReceived(m);
 }
};
void clean(const std::string&p){BDirectory d(p.c_str());BEntry e;while(d.GetNextEntry(&e,false)==B_OK){struct stat s;e.GetStat(&s);if(S_ISDIR(s.st_mode)){BPath path;e.GetPath(&path);clean(path.Path());}e.Remove();}rmdir(p.c_str());}
std::string bytes(const std::string&p){std::ifstream f(p);return {std::istreambuf_iterator<char>(f),{}};}
int main(){
 BApplication app("application/x-vnd.Listi-QueueRegression");char temp[]="/tmp/Listi-queue-XXXXXX";if(!mkdtemp(temp))return 2;std::string root=temp;
 mkdir((root+"/in").c_str(),0700);mkdir((root+"/out").c_str(),0700);
 int checks=0,failures=0;auto check=[&](bool ok,const char*label){++checks;failures+=!ok;std::cout<<(ok?"PASS ":"FAIL ")<<label<<std::endl;};
 auto window=new QueueWindow;window->Show();
 auto wait=[&](const std::function<bool()> &f){for(int i=0;i<400;++i){window->Lock();bool ok=f();window->Unlock();if(ok)return true;snooze(25000);}return false;};
 auto waitLong=[&](const std::function<bool()> &f){for(int i=0;i<800;++i){window->Lock();bool ok=f();window->Unlock();if(ok)return true;snooze(25000);}return false;};
 auto job=[&](int n,int64 tag){auto p=root+"/in/item"+std::to_string(n);Job j{Action::Copy,{p},root+"/out"};FreezeLocalJob(j,j.destination);j.tag=tag;return j;};
 auto archiveJob = [&](const char *leaf, int64 tag) {
   auto entry = PrepareArchiveJob(false, {root + "/in/item0"});
   SetArchiveDestination(entry, root + "/out", leaf);
   entry.archivePasswordToken =
       HoldArchiveCreationPassword(std::make_shared<ArchiveSecret>("fixture"));
   entry.tag = tag;
   return entry;
 };
 auto passwordDiscarded = [](uint64_t token) {
   try {
     TakeArchiveCreationPassword(token);
   } catch (const Cancelled &) {
     return true;
   }
   return false;
 };
 // Called with the window locked, as are all reads from its event vectors.
 auto finished = [&](int64 operation, int64 tag, bool complete, bool cancelled,
                     bool beforeStart) {
   int matches = 0;
   for (const auto &event : window->completed) {
     if (event.GetInt64("operation", 0) != operation)
       continue;
     if (event.GetInt64("tag", -1) != tag ||
         event.GetBool("complete", !complete) != complete ||
         event.GetBool("cancelled", !cancelled) != cancelled ||
         event.GetBool("beforeStart", false) != beforeStart)
       return false;
     ++matches;
   }
   return matches == 1;
 };
 window->Lock();
 auto *operationsView = window->FindView("operations");
 window->queue->SetSeparateWindow(true);
 auto *popup = operationsView ? operationsView->Window() : nullptr;
 if (!popup || popup == window || !popup->Lock()) {
   window->Unlock();
   return 2;
 }
 check(popup->IsHidden() && !window->FindView("operations"),
       "separate presentation starts hidden and leaves no integrated duplicate");
 check(popup->KeyMenuBar() && popup->KeyMenuBar() == popup->FindView("preview size menu"),
       "detached Operations uses its own keyboard menu");
 check(popup->Look() == B_TITLED_WINDOW_LOOK && popup->Feel() == B_NORMAL_WINDOW_FEEL &&
           !(popup->Flags() & (B_NOT_MINIMIZABLE | B_NOT_RESIZABLE | B_NOT_ZOOMABLE)) &&
           popup->Workspaces() == window->Workspaces(),
       "operations is an independent resizable desktop window on the browser workspace");
 popup->Unlock();
 window->Unlock();
 failedWakes=100;
 std::vector<int64> ids;
 for (int i = 0; i < 20; ++i) {
   std::ofstream(root + "/in/item" + std::to_string(i))
       << std::string(32768, char('A' + i));
   ids.push_back(window->queue->Enqueue(job(i, 1000 + i)));
 }
 check(wait([&]{return !window->queue->Busy();}),"20 jobs finish despite failed wakeups and held UI consumption");
 window->Lock();check(window->completed.empty(),"held UI has not consumed terminal state");window->hold=false;window->Unlock();
 check(wait([&]{return window->completed.size()==20;}),"periodic delivery recovers all retained completions");
 window->Lock();
 bool successful = true;
 for (size_t i = 0; i < ids.size(); ++i)
   successful &= ids[i] > 0 && finished(ids[i], 1000 + i, true, false, false);
 check(successful && std::set<int64>(ids.begin(), ids.end()).size() == ids.size(),
       "enqueue IDs remain unique and independent of tags at completion");
 if (!popup->Lock()) {
   window->Unlock();
   return 2;
 }
 auto *compactTitle = dynamic_cast<BStringView *>(popup->FindView("operation"));
 auto *destinationLink = dynamic_cast<BButton *>(popup->FindView("open completed copy destination"));
 auto *compactPath = dynamic_cast<BStringView *>(popup->FindView("current-file"));
 auto *compactSummary = dynamic_cast<BStringView *>(popup->FindView("summary"));
 check(compactTitle && std::string(compactTitle->Text()).find("Copied item19 to ") == 0 &&
           compactPath && compactPath->IsHidden() && compactSummary && compactSummary->IsHidden(),
       "ordinary success is one concise line with the destination");
 struct stat targetInfo;
 const auto *openMessage = destinationLink ? destinationLink->Message() : nullptr;
 check(destinationLink && !destinationLink->IsHidden() && (destinationLink->Flags() & B_NAVIGABLE) &&
           compactTitle && compactTitle->IsHidden() && destinationLink->Messenger() == BMessenger(window) &&
           openMessage && openMessage->what == kOpenCopyDestination &&
           openMessage->GetString("path", "") == root + "/out" && stat((root + "/out").c_str(), &targetInfo) == 0 &&
           openMessage->GetInt32("device", -1) == targetInfo.st_dev &&
           openMessage->GetInt64("node", -1) == int64(targetInfo.st_ino),
       "completed local copy links carry the witnessed destination and target the owning browser from the popup");
 check(!popup->IsHidden() && !popup->IsActive() && !window->FindView("operations") &&
           !(popup->Flags() & (B_AVOID_FRONT | B_AVOID_FOCUS)),
       "ordinary work opens the separate window in the background and leaves it focusable");
 window->queue->Show();
 check(popup->SendBehind(window) == B_OK, "operations can be sent behind its browser");
 popup->Minimize(true);
 BMessage progressEvent(kJobUpdate);
 progressEvent.AddInt64("operation", ids.back());
 window->queue->PresentEvent(progressEvent);
 check(popup->IsMinimized(), "progress leaves a minimized operations window alone");
 window->queue->Show();
 check(!popup->IsMinimized(), "explicit Operations command restores a minimized window");
 BMessage closePopup(B_QUIT_REQUESTED);
 popup->DispatchMessage(&closePopup, popup);
 check(popup->IsHidden(), "closing the popup hides it without destroying reports");
 popup->Unlock();
 window->queue->Show();
 popup->Lock();
 check(!popup->IsHidden() && popup->FindView("operation") == compactTitle,
       "Operations reopens the same report after closing the popup");
 // Show() returns before app_server finishes raising the popup. Settle that
 // transition before asking the browser to be the front tab of a new stack.
 popup->Unlock();
 window->Unlock();
 // Closing hides the popup; the queue owns it until SetSeparateWindow(false).
 // Poll only the observed window, without holding the other window's lock.
 auto waitForFront = [](BWindow *observed) {
   for (int i = 0; i < 400; ++i) {
     {
       BAutolock lock(observed);
       if (!lock.IsLocked()) return false;
       if (observed->IsActive() && observed->IsFront()) return true;
     }
     snooze(25000);
   }
   return false;
 };
 check(waitForFront(popup),
       "reopened Operations is on screen before stacking");
 window->Lock();
 popup->Lock();
 // Exercise app_server stacking rather than simulating a stack flag.
 BWindowStack stack(window);
 check(stack.AddWindow(popup) == B_OK && stack.HasWindow(popup), "fixture stacks operations with its owner");
 popup->Unlock();
 window->Activate();
 window->Unlock();
 // app_server activation and the stack front change are asynchronous.
 check(waitForFront(window),
       "browser tab is active and in front before attention");
 // Enter and leave with the browser locked. Flush popup requests, then
 // let the browser process queued activation messages. Never poll for a
 // return to the browser: an unexpected tab switch must fail the test.
 auto checkBrowserStayedFront = [&](int before, const char *label) {
   popup->Lock();
   popup->Sync();
   popup->Unlock();
   window->Unlock();
   BMessage request(B_GET_SUPPORTED_SUITES), reply;
   const auto status = BMessenger(window).SendMessage(&request, &reply, 1000000, 1000000);
   window->Lock();
   const bool active = window->IsActive();
   const bool front = window->IsFront();
   const int losses = window->deactivations - before;
   const bool stayed = status == B_OK && active && front && losses == 0;
   if (!stayed)
     std::cerr << label << ": barrier=" << status << " active=" << active
               << " front=" << front << " deactivations=" << losses << std::endl;
   check(stayed, label);
 };
 Result fatCopy;
 fatCopy.completed = 1;
 fatCopy.copyLimitations = true;
 check(!fatCopy.NeedsRecoveryAttention(), "successful copy with filesystem limitations is informational");
 BMessage fatDone(kJobDone);
 fatDone.AddString("result", "Copy: 1 completed, 0 skipped, 0 errors. Metadata or filesystem limitations: see Details. Safely eject removable disks.");
 fatDone.AddBool("complete", true);
 fatDone.AddBool("seriousResult", fatCopy.NeedsRecoveryAttention());
 window->Lock();
 int beforeEvent = window->deactivations;
 window->queue->PresentEvent(fatDone);
 auto *attention = window->FindView("operation attention");
 check(attention && attention->IsHidden(), "routine FAT copy shows no error banner");
 checkBrowserStayedFront(beforeEvent, "routine FAT copy leaves the browser tab active and in front");
 Result ordinaryMove;
 ordinaryMove.completed = 1;
 ordinaryMove.recoverableMoves = 1;
 BMessage moveDone(kJobDone);
 moveDone.AddString("result", "Move: 1 completed, 0 skipped, 0 errors. Cross-volume originals kept in source Trash.");
 moveDone.AddBool("complete", true);
 moveDone.AddBool("seriousResult", ordinaryMove.NeedsRecoveryAttention());
 beforeEvent = window->deactivations;
 window->queue->PresentEvent(moveDone);
 check(!ordinaryMove.NeedsRecoveryAttention(), "completed move with the original in Trash is informational");
 check(attention && attention->IsHidden(), "completed cross-volume move shows no error banner");
 checkBrowserStayedFront(beforeEvent, "completed cross-volume move leaves the browser tab active and in front");
 ordinaryMove.unconfirmedDeletions = 1;
 check(ordinaryMove.NeedsRecoveryAttention(), "a recoverable move does not mask an unconfirmed deletion");
 window->Unlock();
 fatCopy.partialCopies = 1;
 check(fatCopy.NeedsRecoveryAttention(), "a partial copy still requires attention");
 BMessage stackedError(kFileErrorSelected);
 stackedError.AddInt64("operation", ids.back());
 stackedError.AddString("error", "Stacked transfer failed");
 window->Lock();
 window->queue->PresentEvent(stackedError);
 window->Unlock();
 check(waitForFront(popup),
       "new error activates and brings the operations tab to the front");
 window->Lock();
 window->Activate();
 window->Unlock();
 check(waitForFront(window), "user returns to the active foreground browser tab");
 window->Lock();
 beforeEvent = window->deactivations;
 window->queue->PresentEvent(stackedError);
 checkBrowserStayedFront(beforeEvent, "duplicate error leaves the browser tab active and in front");
 auto *ack = dynamic_cast<BButton *>(window->FindView("dismiss action notice"));
 check(ack && ack->Message(), "dismiss control has a bound message");
 if (ack && ack->Message()) {
   BMessage acknowledgement(*ack->Message());
   window->queue->PresentEvent(acknowledgement);
 }
 check(window->queue->ErrorDismissed(ids.back()), "dismissal acknowledges the stacked error");
 beforeEvent = window->deactivations;
 window->queue->PresentEvent(stackedError);
 checkBrowserStayedFront(beforeEvent, "dismissed error leaves the browser tab active and in front");
 popup->Lock();
 check(stack.RemoveWindow(popup) == B_OK, "fixture unstacks operations");
 popup->Unlock();
 window->queue->SetSeparateWindow(false);
 check(window->FindView("operations") == operationsView,
       "integrated presentation restores the same view to its browser");
 window->queue->Collapse();
 window->Unlock();
 bool intact=true;for(int i=0;i<20;++i)intact&=bytes(root+"/out/item"+std::to_string(i))==std::string(32768,char('A'+i));check(intact,"all 20 destinations contain exact payloads");

 measuredFolder = root + "/in/tree";
 mkdir(measuredFolder.c_str(), 0700);
 std::ofstream(measuredFolder + "/nested") << "entry";
 Job folderJob{Action::Copy, {measuredFolder}, root + "/out"};
 FreezeLocalJob(folderJob, folderJob.destination);
 const auto started = system_time();
 window->queue->Enqueue(folderJob);
 const bool folderFinished = wait([&]{return !window->queue->Busy();});
 std::cout << "Folder copy: " << rootDirectoryOpens.load() << " root opens in "
           << system_time() - started << " us including test polling\n";
 check(folderFinished && rootDirectoryOpens == 1 &&
           bytes(root + "/out/tree/nested") == "entry",
       "folder copy opens its tree once, without a progress pre-scan");
 std::ofstream(root + "/in/item0") << "must not replace the destination";
 std::ofstream(root + "/in/item20") << "following job";
 const auto active = window->queue->Enqueue(job(0, 101));
 if (!wait([&] { return window->conflicts.size() == 1; }))
   return 2;
 window->Lock();
 auto pause = dynamic_cast<BButton *>(window->FindView("pause"));
 auto cancelJob = dynamic_cast<BButton *>(window->FindView("cancel-job"));
 auto cancelAll = dynamic_cast<BButton *>(window->FindView("cancel-all"));
 auto summary = dynamic_cast<BStringView *>(window->FindView("summary"));
 if (!pause || !cancelJob || !cancelAll || !summary) {
   window->Quit();
   clean(root);
   return 2;
 }
 auto *repeat = dynamic_cast<BCheckBox *>(window->FindView("repeat-conflict"));
 check(repeat && repeat->Value() == B_CONTROL_OFF &&
           window->FindView("Replace") && window->FindView("Skip") && window->FindView("Keep both") &&
           !window->FindView("Replace all") && !window->FindView("Skip all"),
       "single-file conflict choices do not implicitly apply to a batch");
 BMessage oldConflict = window->conflicts.back();
 const char *incoming = nullptr, *existing = nullptr, *proposed = nullptr;
 check(oldConflict.GetInt64("request", 0) > 0 &&
           oldConflict.FindString("detail", 0, &incoming) == B_OK &&
           oldConflict.FindString("detail", 1, &existing) == B_OK &&
           oldConflict.FindString("detail", 2, &proposed) == B_OK &&
           std::string(incoming).find("/in/item0") != std::string::npos &&
           std::string(existing).find("32768 bytes, modified") != std::string::npos &&
           std::string(proposed).find("/out/item0 (2)") != std::string::npos,
       "local file conflict delivers worker metadata and proposed name with request ID");
 BMessage oldPause(*pause->Message()), oldCancel(*cancelJob->Message()),
     oldCancelAll(*cancelAll->Message());
 const std::string conflictText = summary->Text();
 BMessage delayedFile(kJobUpdate);
 delayedFile.AddInt64("operation", active);
 delayedFile.AddInt64("bytes", 17);
 delayedFile.AddString("path", "/older/progress/file");
 window->queue->PresentEvent(delayedFile);
 auto *questionPath = dynamic_cast<BStringView *>(window->FindView("current-file"));
 check(questionPath && std::string(questionPath->Text()) == oldConflict.GetString("path", "") &&
           conflictText == summary->Text(),
       "late progress within this same job preserves the displayed conflict path and question");
 check(oldConflict.GetInt64("operation", 0) == active &&
           oldPause.GetInt64("operation", 0) == active &&
           oldCancel.GetInt64("operation", 0) == active &&
           oldCancelAll.GetInt64("operation", 0) == active &&
           conflictText.find("item0 already exists") != std::string::npos,
       "active conflict and native controls carry the enqueue ID");
 window->queue->SetSeparateWindow(true);
 popup = operationsView->Window();
 if (!popup || popup == window || !popup->Lock()) {
   window->Unlock();
   return 2;
 }
 popup->DispatchMessage(&closePopup, popup);
 auto *skip = dynamic_cast<BButton *>(popup->FindView("Skip"));
 BLooper *recipient = nullptr;
 if (skip)
   skip->Messenger().Target(&recipient);
 check(!popup->IsHidden() && window->queue->Busy() && skip &&
           recipient == popup &&
           skip->Message()->GetInt64("request", 0) == oldConflict.GetInt64("request", -1),
       "switching a live conflict preserves its visible choices and rebinds controls");
 popup->Unlock();
 window->queue->SetSeparateWindow(false);
 recipient = nullptr;
 if (skip)
   skip->Messenger().Target(&recipient);
 check(!summary->IsHidden() && recipient == window &&
           std::string(summary->Text()) == conflictText,
       "returning a live conflict to the browser preserves the decision");
 window->Unlock();

 auto removed = archiveJob("targeted.zip", 102);
 for (int i = 1; i <= 50; ++i)
   removed.sources.push_back(root + "/in/pending" + std::to_string(i));
 const auto pending = window->queue->Enqueue(removed);
 const auto following = window->queue->Enqueue(job(20, 103));
 auto rowBar = [&](int64 id) {
   return dynamic_cast<BStatusBar *>(window->FindView(("queue progress " + std::to_string(id)).c_str()));
 };
 auto queuedCount = [&](const char *expected) {
   auto *label = dynamic_cast<BStringView *>(window->FindView("queue count"));
   return label && !label->IsHidden() && std::string(label->Text()) == expected;
 };
 auto foldQueue = [&] {
   auto *button = dynamic_cast<BButton *>(window->FindView("queue fold"));
   return button && button->Invoke() == B_OK;
 };
 check(wait([&] {
   auto *a = rowBar(active), *b = rowBar(pending), *c = rowBar(following);
   auto *rows = window->FindView("live queue rows");
   if (!queuedCount("1 running · 2 waiting") || !rows || !a || !b || !c) return false;
   auto *viewport = rows->Parent();
   if (!viewport->ConvertToScreen(viewport->Bounds()).Contains(c->ConvertToScreen(c->Bounds()))) return false;
   return !a->IsHidden() && strstr(a->Text(), "Waiting for decision") && rows->ChildAt(0) == a->Parent() &&
          rows->ChildAt(1) == b->Parent() && rows->ChildAt(2) == c->Parent() &&
          a->Frame().left == b->Frame().left && b->Frame().left == c->Frame().left &&
          b->CurrentValue() == 0 && c->CurrentValue() == 0 &&
          std::string(b->Text()) == "Waiting" && std::string(c->Text()) == "Waiting";
 }), "active and both waiting jobs have visible ordered individual progress bars");
 auto *detailButton = dynamic_cast<BButton *>(window->FindView("operation details"));
 check(wait([&] {
   auto *label = dynamic_cast<BStringView *>(rowBar(pending)->Parent()->ChildAt(0));
   return label && std::string(label->Text()) == "Create archive: item0 (+50)" &&
          detailButton && std::string(detailButton->Label()) == "Show details" &&
          cancelJob->IsHidden() && !window->FindView("Abort")->IsHidden() &&
          !pause->IsHidden() && questionPath->IsHidden() && repeat->IsHidden() && !skip->IsHidden() &&
          !summary->IsHidden() && std::string(summary->Text()).find("item0") != std::string::npos &&
          window->FindView("history")->IsHidden() && window->FindView("progress")->IsHidden();
 }), "compact conflict shows its question and choices, not duplicate progress or history");
 window->Lock();
 window->queue->SetSeparateWindow(true);
 auto *compactWindow = operationsView->Window();
 if (!compactWindow || compactWindow == window || !compactWindow->Lock()) return 2;
 window->Unlock();
 compactWindow->Unlock();
 auto frames = [&] {
   BAutolock lock(compactWindow);
   if (!lock.IsLocked()) return false;
   auto frame = [&](const char *name) {
     auto *v = compactWindow->FindView(name);
     return v->ConvertToScreen(v->Bounds());
   };
   // A single-file conflict on fixed BFS offers a backup before Keep both.
   const bool offersBackup = oldConflict.GetBool("offerBackup", false);
   auto *backup = compactWindow->FindView("Back up and replace");
   if (!backup || (!backup->IsHidden()) != offersBackup) return false;
   const auto keep = frame("Keep both"), skipFrame = frame("Skip"), last = frame("Abort");
   const auto first = offersBackup ? frame("Back up and replace") : keep;
   const auto header = frame("queue count"), pauseFrame = frame("pause");
   const auto foldFrame = frame("queue fold"), detail = frame("operation details");
   const auto gap = [](BRect left, BRect right) { return right.left - left.right - 1; };
   const auto close = [&](BRect left, BRect right) { return gap(left, right) >= 5 && gap(left, right) <= 8; };
   if (detail.right > compactWindow->Frame().right || last.bottom > compactWindow->Frame().bottom) return false;
   std::cout << "Compact " << compactWindow->Bounds().Width() << "x" << compactWindow->Bounds().Height()
             << ": Keep both/Skip gap " << gap(keep, skipFrame) << "; Skip/Abort gap " << gap(skipFrame, last)
             << "; view controls gap " << gap(foldFrame, detail) << std::endl;
   return (!offersBackup || (close(first, keep) && first.top == keep.top)) &&
          close(keep, skipFrame) && close(skipFrame, last) && keep.top == skipFrame.top && keep.top == last.top &&
          first.left == frame("summary").left && first.top > frame("summary").bottom &&
          pauseFrame.top == foldFrame.top && close(header, pauseFrame) && close(foldFrame, detail) &&
          detail.right <= compactWindow->Frame().right;
 };
 check(wait(frames), "ordinary window packs answer buttons and groups header controls");
 compactWindow->Lock();
 compactWindow->ResizeTo(380, compactWindow->Bounds().Height());
 compactWindow->Unlock();
 check(wait(frames), "narrow window preserves native control spacing and placement");
 window->Lock();
 window->queue->SetSeparateWindow(false);
 window->Unlock();
 check(wait(foldQueue) && wait([&] { return rowBar(active) && rowBar(active)->IsHidden() &&
       queuedCount("1 running · 2 waiting") && !skip->IsHidden() && !summary->IsHidden(); }), "fold hides rows but not the live count");
 window->Lock();
 if (!detailButton || detailButton->Invoke() != B_OK) return 2;
 window->Unlock();
 check(wait([&] {return !questionPath->IsHidden() && !window->FindView("recent events")->IsHidden();}), "details disclose conflict paths and job history");
 window->Lock();
 auto *activeRows = dynamic_cast<BListView *>(window->FindView("active jobs"));
 auto *recentRows =
     dynamic_cast<BListView *>(window->FindView("recent events"));
 auto historyView = dynamic_cast<BTextView *>(window->FindView("history"));
 auto cancelWaiting = dynamic_cast<BButton *>(window->FindView("cancel-waiting"));
 auto nextPage = dynamic_cast<BButton *>(window->FindView("next-results"));
 auto clearReports = dynamic_cast<BButton *>(window->FindView("clear-finished"));
 window->Unlock();
 // Called under the window lock. Use the same messages as keyboard or mouse input.
 auto select = [&](int64 id) {
   if (!activeRows || !recentRows)
     return false;
   if (!id && recentRows->CountItems()) {
     recentRows->Select(0);
     return true;
   }
   for (auto *list : {activeRows, recentRows})
     for (int32 i = 0; i < list->CountItems(); ++i) {
       auto item = static_cast<BStringItem *>(list->ItemAt(i));
       if (std::string(item->Text()).find("#" + std::to_string(id) + " ") !=
           std::string::npos) {
         list->Select(i);
         return true;
       }
     }
   return false;
 };
 auto reportText = [&] { return std::string(historyView ? historyView->Text() : ""); };
 check(wait([&] { return select(pending); }) &&
           wait([&] { return cancelWaiting && cancelWaiting->IsEnabled() &&
                              cancelWaiting->Message()->GetInt64("operation", 0) == pending; }),
       "a waiting job can be selected by its accepted ID in the job picker");
 window->Lock();
 if (!cancelWaiting || !clearReports || !nextPage || !historyView) {
   window->Unlock();
   return 2;
 }
 cancelWaiting->Invoke();
 window->Unlock();
 check(wait([&] { return finished(pending, 102, false, true, true); }) &&
           !window->queue->CancelOperation(pending) &&
           passwordDiscarded(removed.archivePasswordToken),
       "Cancel selected retains the waiting job's identity and releases its password");
 check(wait([&] {
   return queuedCount("1 running · 1 waiting") && !rowBar(pending) &&
          rowBar(following) && rowBar(following)->IsHidden();
 }), "cancelling the waiting selection removes just that job from the live queue");
 check(wait(foldQueue) && wait([&] { return rowBar(following) && !rowBar(following)->IsHidden(); }),
       "reopening shows the updated waiting row");
 auto pendingReport = window->queue->Report(pending);
 const auto finalPage = pendingReport ? pendingReport->details->Page(50, 50)
                                      : Listi::ReportPage{};
 check(finalPage.total == 51 && finalPage.outcomes.size() == 1 &&
           finalPage.outcomes.front().source == removed.sources[50] &&
           finalPage.outcomes.front().status == "unprocessed",
       "a pending cancellation retains all untouched entries independently of the UI");
 bool privateSnapshot = false;
 if (pendingReport && !pendingReport->savedPath.empty()) {
   std::string title, savedSummary;
   auto saved = Listi::JobReportStore::OpenSnapshot(pendingReport->savedPath, title, savedSummary);
   privateSnapshot = saved->IsArchiveCreation() && saved->OutcomeCount() == 0 &&
       savedSummary.find("Cancelled before starting") != std::string::npos &&
       savedSummary.find("Selected inputs: 51") != std::string::npos &&
       bytes(pendingReport->savedPath).find("pending50") == std::string::npos;
 }
 check(privateSnapshot, "the saved cancellation keeps the input count but not the live page of source names");
 window->Lock();
 check(nextPage->IsEnabled() && reportText().find("Showing 1 to 50 of 51") != std::string::npos &&
           reportText().find("Not processed: " + removed.sources[0]) != std::string::npos,
       "selected job displays unprocessed paths and pages large results");
 nextPage->Invoke();
 window->Unlock();
 check(wait([&] { return reportText().find("Not processed: " + removed.sources[50]) != std::string::npos; }),
       "last page exposes the final entry rather than truncating history");
 window->Lock();
 check(pause->IsEnabled() && cancelJob->IsEnabled() &&
           conflictText == summary->Text(),
       "pending cancellation leaves the displayed active conflict alone");
 window->FindView("operations")->MessageReceived(&oldPause);
 check(!pause->IsHidden() && std::string(pause->Label()) == "Resume", "paused job offers Resume during a decision");
 window->FindView("operations")->MessageReceived(&oldPause);
 check(!pause->IsHidden() && std::string(pause->Label()) == "Pause", "paused job resumes during a decision");
 window->FindView("operations")->MessageReceived(&oldPause);
 window->FindView("operations")->MessageReceived(&oldCancel);
 check(!window->queue->CancelOperation(active) &&
           !window->queue->Answer(Decision::Replace,
                              oldConflict.GetInt64("request", 0)),
       "Cancel job unblocks a paused conflict without accepting an answer");
 window->Unlock();
 check(wait([&] {
         return finished(active, 101, false, true, false) &&
                finished(following, 103, true, false, false);
       }) && bytes(root + "/out/item20") == "following job" &&
           bytes(root + "/out/item0") == std::string(32768, 'A'),
       "Cancel job keeps the following job and does not replace the conflict");

 const auto batchActive = window->queue->Enqueue(job(0, 201));
 if (!wait([&] { return window->conflicts.size() == 2; }))
   return 2;
 const auto tagged = window->queue->Enqueue(job(1, 202));
 auto untaggedJob = archiveJob("batch.zip", 0);
 const auto untagged = window->queue->Enqueue(untaggedJob);
 window->Lock();
 BMessage stale(kJobUpdate);
 stale.AddInt64("operation", active);
 stale.AddBool("start", true);
 stale.AddString("title", "STALE JOB");
 window->queue->PresentEvent(stale);
 window->queue->PresentEvent(oldConflict);
 window->FindView("operations")->MessageReceived(&oldPause);
 window->FindView("operations")->MessageReceived(&oldCancel);
 window->FindView("operations")->MessageReceived(&oldCancelAll);
 check(cancelJob->Message()->GetInt64("operation", 0) == batchActive &&
           pause->IsEnabled() && std::string(pause->Label()) == "Pause" &&
           conflictText == summary->Text() &&
           !window->queue->CancelOperation(active) &&
           !window->queue->Cancel(active) &&
           !window->queue->Pause(active) &&
           !window->queue->Answer(Decision::Abort,
                                  oldConflict.GetInt64("request", 0)),
       "delayed controls, progress and choices cannot affect the newer job");
 auto progress = dynamic_cast<BStatusBar *>(window->FindView("progress"));
 BMessage estimate(kJobUpdate);
 estimate.AddInt64("operation", batchActive);
 estimate.AddInt64("total", 100);
 window->queue->PresentEvent(estimate);
 BMessage transferred(kJobUpdate);
 transferred.AddInt64("operation", batchActive);
 transferred.AddInt64("bytes", 40);
 window->queue->PresentEvent(transferred);
 auto *batchRow = rowBar(batchActive);
 check(batchRow && batchRow->CurrentValue() == 40 && strstr(batchRow->Text(), "40%"),
       "next active job shows its own measured progress");
 estimate.ReplaceInt64("total", 0);
 window->queue->PresentEvent(estimate);
 check(batchRow && batchRow->CurrentValue() == 0 && !strchr(batchRow->Text(), '%') &&
       strstr(batchRow->Text(), "40"), "unknown total displays activity and bytes but not a percent");
 estimate.ReplaceInt64("total", 100);
 window->queue->PresentEvent(estimate);
 transferred.ReplaceInt64("bytes", 110);
 window->queue->PresentEvent(transferred);
 check(batchRow && batchRow->CurrentValue() == 99 && strstr(batchRow->Text(), "99%") &&
           progress && progress->CurrentValue() > 0 &&
           progress->CurrentValue() < progress->MaxValue(),
       "transferring all estimated bytes does not imply the job committed");
 BMessage pauseBatch(*pause->Message());
 BMessage cancelBatch(*cancelAll->Message());
 window->FindView("operations")->MessageReceived(&pauseBatch);
 check(batchRow && strstr(batchRow->Text(), "Paused"), "active row reports pause");
 window->FindView("operations")->MessageReceived(&cancelBatch);
 check(!window->queue->Cancel(batchActive), "Cancel all rejects a repeat");
 window->Unlock();
 check(wait([&] {
         return !window->queue->Busy() &&
                queuedCount("0 running · 0 waiting") &&
                !compactTitle->IsHidden() && strstr(compactTitle->Text(), "cancel") &&
                finished(batchActive, 201, false, true, false) &&
                finished(tagged, 202, false, true, true) &&
                finished(untagged, 0, false, true, true);
       }) && passwordDiscarded(untaggedJob.archivePasswordToken),
       "Cancel all releases a paused conflict and tagged and untagged jobs");

 window->Lock();
 window->queue->SetSeparateWindow(true);
 popup = operationsView->Window();
 if (!popup || popup == window || !popup->Lock()) {
   window->Unlock();
   return 2;
 }
 popup->Minimize(true);
 popup->Unlock();
 window->Unlock();
 const auto fresh = window->queue->Enqueue(job(0, 301));
 if (!wait([&] { return window->conflicts.size() == 3; }))
   return 2;
 window->Lock();
 const auto request = window->conflicts.back().GetInt64("request", 0);
 auto *mirror = dynamic_cast<BTextView *>(window->FindView("operation attention text"));
 check(mirror && !mirror->IsHidden() &&
           std::string(mirror->Text()).find(window->conflicts.back().GetString("path", "")) != std::string::npos &&
           window->FindView("open operation details") && popup->IsMinimized(),
       "unstacked decision shows its path and Operations action in its owner without activation");
 window->queue->SetSeparateWindow(false);
 window->Unlock();
 check(window->queue->Answer(Decision::Skip, request) &&
           !window->queue->Answer(Decision::Replace, request),
       "new conflict accepts exactly one answer after cancellation");
 check(wait([&] { return finished(fresh, 301, false, false, false) && !compactTitle->IsHidden() &&
                         strstr(compactTitle->Text(), "1 skipped"); }),
       "fresh skipped job reaches terminal state");

 const auto source = root + "/in/item0";
 const auto destination = root + "/out/item0";
 BMessage retained(kJobDone);
 retained.AddString("result", "Move: 0 completed, 0 skipped, 0 errors. Cancelled;");
 retained.AddString("retainedSource", source.c_str());
 retained.AddString("retainedDestination", destination.c_str());
 window->Lock();
 check(reportText().find("Not processed: " + removed.sources[50]) != std::string::npos,
       "later completions do not replace the selected older report");
 select(0);
 window->Unlock();
 check(wait([&] { return reportText().find("Copy:") != std::string::npos; }),
       "recent activity can be reopened");
 window->Lock();
 auto *notice =
     dynamic_cast<BTextView *>(window->FindView("operation attention text"));
 auto *dismiss =
     notice ? dynamic_cast<BButton *>(window->FindView("dismiss action notice"))
            : nullptr;
 BMessage error(kFileErrorSelected);
 error.AddString("error", "Unread transfer error");
 window->queue->PresentEvent(error);
 window->queue->PresentEvent(retained);
 check(notice &&
           std::string(notice->Text()).find(destination) != std::string::npos &&
           dismiss,
       "the newest held-copy notice appears first");
 auto acknowledge = [&] {
   if (dismiss && notice) {
     BMessage acknowledgement(*dismiss->Message());
     window->queue->PresentEvent(acknowledgement);
   }
 };
 if (dismiss) {
   acknowledge();
   check(std::string(notice->Text()).find("Error: Unread transfer error") != std::string::npos,
         "older unread transfer error remains after acknowledging the newest notice");
   acknowledge();
   check(notice && std::string(notice->Text()).find("Unread transfer error") ==
                       std::string::npos,
         "acknowledgment does not acknowledge any older notices");
 }
 select(0);
 window->Unlock();
 check(wait([&] {
         return reportText().find("Complete copy kept at:") !=
                std::string::npos;
       }),
       "retained copy can be opened as a single selectable outcome");
 window->Lock();
 const std::string history = reportText();
 check(history.find("0 errors. Cancelled") != std::string::npos &&
           history.find("Complete copy kept at: " + destination) !=
               std::string::npos &&
           history.find("Listi did not remove anything from the source: " +
                        source) != std::string::npos,
       "cancelled move history reports both retained paths without an error");
 window->Unlock();

 const auto renameFolder = root + "/in";
 const auto one = renameFolder + "/item2", two = renameFolder + "/item3";
 BulkRenameOptions swapNames;
 swapNames.overrides = {{one, Leaf(two)}, {two, Leaf(one)}};
 auto preview = PreviewBulkRename(FreezeBulkRename(renameFolder, {one, two}), swapNames);
 check(preview.HasValidChanges(), "two-file swap has a current validated preview");
 auto swap = preview.job;
 swap.tag = 350;
 check(!window->queue->CanUndoBulkRename(),
       "undo is unavailable before any completed batch");
 const auto swapped = window->queue->Enqueue(swap);
 check(wait([&] { return finished(swapped, 350, true, false, false); }) &&
           window->queue->CanUndoBulkRename() &&
           bytes(one) == std::string(32768, 'D') &&
           bytes(two) == std::string(32768, 'C'),
       "queued swap publishes both exact payloads and makes undo available");
 const auto busy = window->queue->Enqueue(job(0, 351));
 if (!wait([&] { return window->conflicts.size() == 4; }))
   return 2;
 check(!window->queue->CanUndoBulkRename() &&
           !window->queue->EnqueueBulkRenameUndo() &&
           window->queue->CancelOperation(busy) &&
           wait([&] { return !window->queue->Busy(); }),
       "undo cannot interleave with earlier active operations");
 const auto undone = window->queue->EnqueueBulkRenameUndo();
 check(undone && wait([&] {
   for (const auto &event : window->completed)
     if (event.GetInt64("operation", 0) == undone)
       return event.GetBool("complete", false);
   return false;
 }) && !window->queue->CanUndoBulkRename() &&
     bytes(one) == std::string(32768, 'C') && bytes(two) == std::string(32768, 'D'),
       "one undo restores both payloads and consumes the successful batch");

 // Failures and successful rows must both remain accessible past page one.
 const auto reportFolder = root + "/in/report-tree";
 mkdir(reportFolder.c_str(), 0700);
 for (int i = 0; i < 105; ++i)
   std::ofstream(reportFolder + "/leaf" + std::to_string(i)) << i;
 Job paged{Action::Copy, {reportFolder}, root + "/out"};
 for (int i = 0; i < 55; ++i)
   paged.sources.push_back(root + "/in/missing" + std::to_string(i));
 const auto pagedId = window->queue->Enqueue(paged);
 check(waitLong([&] { return finished(pagedId, 0, false, false, false); }),
       "file tree and missing selections finish in one actual queued job");
 if (const auto report = window->queue->Report(pagedId)) {
   std::set<std::string> files, failuresSeen;
   size_t errorsSeen = 0;
   bool completePages = true;
   for (size_t first = 0; first < 216; first += 50) {
     const auto page = report->details->Page(first, 50);
     completePages &= !page.incomplete && page.total == 216;
     errorsSeen += page.errors.size();
     for (const auto &row : page.outcomes) {
       if (row.status == "copied" && row.source != reportFolder &&
           bytes(row.destination) == Leaf(row.source).substr(4))
         files.insert(row.source);
       if (row.status == "failed" && !row.detail.empty())
         failuresSeen.insert(row.source);
     }
   }
   check(completePages && errorsSeen == 55 && files.size() == 105 &&
             failuresSeen.size() == 55,
         "disk pages preserve every copied result and missing-file error without duplicates");
 } else {
   check(false, "mixed job report is available");
 }

 Listi::JobReportStore receipts;
 EntryOutcome upload{"source", "destination", "outcome unknown", "Transfer interrupted"};
 upload.upload.emplace();
 upload.upload->publication = Publication::Unknown;
 upload.upload->recoveryPaths = {"staged path", "backup path"};
 receipts.WriteOutcome(upload, false);
 receipts.Seal();
 const auto receiptPage = receipts.Page(0, 50);
 check(receiptPage.outcomes.size() == 1 &&
           receiptPage.outcomes[0].status == "outcome unknown" &&
           receiptPage.outcomes[0].detail.find("Destination publication not confirmed") != std::string::npos &&
           receiptPage.outcomes[0].detail.find("staged path") != std::string::npos &&
           receiptPage.outcomes[0].detail.find("backup path") != std::string::npos,
       "uncertain publication and both recovery names survive disk paging");

 std::vector<int64> historyIds;
 for (size_t i = 0; i < OperationQueue::kFinishedReportLimit + 1; ++i) {
   Job folder{Action::MakeDirectory, {}, root + "/history-" + std::to_string(i)};
   historyIds.push_back(window->queue->Enqueue(folder));
 }
 check(wait([&] { return finished(historyIds.back(), 0, true, false, false); }) &&
           !window->queue->Report(pagedId) && !window->queue->Report(historyIds.front()) &&
           window->queue->Report(historyIds[1]) && window->queue->Report(historyIds.back()),
       "history expires the oldest completed reports at its explicit limit");

 // Simulate the post-I/O-failure state without touching faulty media.
 const auto holdForDetach = window->queue->Enqueue(job(0, 400));
 if (!wait([&] { return window->conflicts.size() == 5; }))
   return 2;
 const auto unavailable = root + "/detached";
 mkdir(unavailable.c_str(), 0700);
 mkdir((unavailable + "/nested").c_str(), 0700);
 Job blocked{Action::Copy, {one}, unavailable + "/nested"};
 FreezeLocalJob(blocked, blocked.destination);
 blocked.tag = 401;
 const auto blockedId = window->queue->Enqueue(blocked);
 Job healthy{Action::MakeDirectory, {}, root + "/detached-sibling"};
 const auto healthyId = window->queue->Enqueue(healthy);
 InterruptedVolumes().Block(unavailable);
 check(window->queue->CancelOperation(holdForDetach) &&
           wait([&] { return finished(blockedId, 401, false, false, false) &&
                             finished(healthyId, 0, true, false, false); }) &&
           access((blocked.destination + "/" + Leaf(one)).c_str(), F_OK) != 0 &&
           access(healthy.destination.c_str(), F_OK) == 0,
       "a waiting job cannot enter the interrupted volume; independent local work still runs");
 check(wait([&] {
         for (const auto &event : window->completed)
           if (event.GetInt64("operation", 0) == blockedId) {
             const std::string error = event.GetString("error", "");
             return !event.HasString("compactResult") &&
                    error.find(blocked.destination) != std::string::npos;
           }
         return false;
       }),
       "queue reports the exact unavailable endpoint and no compact success");
 check(window->queue->Enqueue(blocked) == 0,
       "a new job cannot be queued against the blocked volume");

 window->Lock();
 for (int i = 0; i < 24; ++i)
   acknowledge();
 auto reportFileError = [&](const char *path) {
   BMessage error(kFileProgress);
   error.AddInt32("state", 3);
   error.AddInt64("operation", 9001);
   error.AddString("path", path);
   error.AddString("error", path);
   window->queue->PresentEvent(error);
 };
 reportFileError("first file");
 reportFileError("second file");
 acknowledge();
 check(window->queue->ErrorDismissed(9001, "second file") &&
           !window->queue->ErrorDismissed(9001, "first file") &&
           !window->queue->ErrorDismissed(9001),
       "acknowledging one file before completion does not acknowledge the rest of the operation");
 BMessage failure(kJobDone);
 failure.AddInt64("operation", 9001);
 failure.AddString("issue", "Multiple files failed");
 window->queue->PresentEvent(failure);
 check(std::string(compactTitle->Text()) == "Needs attention",
       "a multi-file failure remains visible after one early acknowledgement");
 acknowledge();
 acknowledge();
 check(std::string(compactTitle->Text()) == "Failure acknowledged",
       "dismissing the final alert clears Needs attention without reporting success");
 window->Unlock();

 // Once this job has delivered a source, even a stale/repeated Replace
 // answer must not overwrite it. Exercise the actual queue answers and UI.
 const auto secondFolder = root + "/other-input";
 mkdir(secondFolder.c_str(), 0700);
 const auto firstSource = root + "/in/conflict", secondSource = secondFolder + "/conflict";
 std::ofstream(firstSource) << "first";
 std::ofstream(secondSource) << "second";
 Job colliding{Action::Move, {firstSource, secondSource}, root + "/out"};
 FreezeLocalJob(colliding, colliding.destination);
 const auto conflictJob = window->queue->Enqueue(colliding);
 if (!wait([&] { return window->conflicts.size() == 6; }))
   return 2;
 window->Lock();
 const auto collision = window->conflicts.back();
 const auto collisionRequest = collision.GetInt64("request", 0);
 auto *replace = window->FindView("Replace");
 auto *keep = window->FindView("Keep both");
 check(collision.GetBool("separateOnly", false) && replace && replace->IsHidden() &&
           keep && !keep->IsHidden() && !window->queue->Answer(Decision::ReplaceAll, collisionRequest) &&
           !window->queue->Answer(Decision::Replace, collisionRequest),
       "same-job collision hides replacement and refuses stale Replace answers");
 window->Unlock();
 check(window->queue->Answer(Decision::KeepBoth, collisionRequest) &&
           wait([&] { return window->queue->Report(conflictJob) != nullptr; }) &&
           bytes(root + "/out/conflict") == "first" && bytes(root + "/out/conflict (2)") == "second" &&
           access(firstSource.c_str(), F_OK) != 0 && access(secondSource.c_str(), F_OK) != 0,
       "Keep both transfers both source payloads to separate recoverable names");

 // A real mixed result must not turn one failure into a claim that nothing was copied.
 const std::string regular = root + "/in/partial-good",
                   fifo = root + "/in/partial-pipe";
 std::ofstream(regular) << "published";
 check(mkfifo(fifo.c_str(), 0600) == 0,
       "partial receipt fixture creates its special file");
 Job mixed{Action::Copy, {regular, fifo}, root + "/out"};
 FreezeLocalJob(mixed, mixed.destination);
 const auto mixedId = window->queue->Enqueue(mixed);
 check(
     wait([&] {
       for (const auto &event : window->completed)
         if (event.GetInt64("operation", 0) == mixedId) {
           const std::string row = event.GetString("caption", "");
           return row.find("1 copied, 1 error: special files are not copied") !=
                      std::string::npos &&
                  row.find("partial-pipe") != std::string::npos &&
                  row.find(root) == std::string::npos;
         }
       return false;
     }) &&
         bytes(root + "/out/partial-good") == "published" &&
         access((root + "/out/partial-pipe").c_str(), F_OK) != 0,
     "partial receipt leads with the published count, records the specific reason and matches both destinations");

 auto waitForQuestion = [&](int64 id, const char *flag = nullptr) {
   return wait([&] {
     if (window->conflicts.empty())
       return false;
     const auto &event = window->conflicts.back();
     return event.GetInt64("operation", 0) == id && (!flag || event.GetBool(flag, false));
   });
 };
 check(wait([&] {return detailButton->Invoke() == B_OK;}) &&
       wait([&] {return historyView->IsHidden();}), "details can be hidden independently");
 // All submissions, including direct queue jobs, ask about the exact file.
 // Ordinary Replace/Keep Both and an answer for an old request are not consent.
 for (const std::string scheme : {"ftp", "ftps"}) {
   const auto destination = scheme + "://127.0.0.1:1/";
   SetConnection(destination, {});
   const auto id = window->queue->Enqueue({Action::Copy, {root + "/in/item0"}, destination});
   if (!id || !waitForQuestion(id, "ftpName")) return 2;
   window->Lock();
   const auto question = window->conflicts.back();
   const auto ticket = question.GetInt64("request", 0);
   auto *unique = window->FindView("Server name (keep both)");
   check(unique && !unique->IsHidden() && !skip->IsHidden() && !summary->IsHidden() &&
             questionPath->IsHidden() && historyView->IsHidden() && !window->FindView("Use requested name") &&
             question.GetString("path", "") == ChildLocation(destination, "item0") &&
             !window->queue->Answer(Decision::Replace, ticket) &&
             !window->queue->Answer(Decision::KeepBoth, ticket) &&
             !window->queue->Answer(Decision::FtpServerName, ticket - 1),
         "FTP naming choice is bound to the exact destination and current question");
   window->Unlock();
   check(window->queue->Answer(Decision::Skip, ticket) &&
             wait([&] { return window->queue->Report(id) != nullptr; }),
         "FTP Skip dismisses this file without any network access");
 }

 const auto renameSource = root + "/in/ui-source", renameTarget = root + "/in/ui-target";
 std::ofstream(renameSource) << "chosen";
 std::ofstream(renameTarget) << "old target";
 Job renameJob{Action::Rename, {renameSource}, root + "/in"};
 FreezeLocalJob(renameJob, renameJob.destination);
 renameJob.destination = renameTarget;
 window->Lock();
 const auto questionsBeforeRename = window->conflicts.size();
 window->Unlock();
 const auto renameId = window->queue->Enqueue(renameJob);
 check(wait([&] {
           return finished(renameId, 0, false, false, false) &&
                  window->conflicts.size() == questionsBeforeRename;
         }) &&
           bytes(renameTarget) == "old target" && bytes(renameSource) == "chosen",
       "the native queue refuses an occupied local rename without asking to replace");

 renameJob.destination = root + "/in/ui-renamed";
 const auto renameRetry = window->queue->Enqueue(renameJob);
 check(wait([&] {
           return finished(renameRetry, 0, true, false, false) &&
                  window->conflicts.size() == questionsBeforeRename;
         }) &&
           access(renameSource.c_str(), F_OK) != 0 &&
           bytes(renameJob.destination) == "chosen" && bytes(renameTarget) == "old target",
       "the native queue completes a local rename under a free name");

 // A real local multi-file copy is held at its first file conflict.
 const auto previewIn = root + "/preview-in", previewOut = root + "/preview-out";
 for (const auto &path : {previewIn, previewOut}) {
   mkdir(path.c_str(), 0700);
   mkdir((path + "/nested").c_str(), 0700);
   std::ofstream(path + "/first") << "same before replacement";
   std::ofstream(path + "/nested/equal") << "same content";
   std::ofstream(path + "/different") << (path == previewIn ? "abc" : "abd");
   std::ofstream(path + "/unselected") << "unrelated";
 }
 std::ofstream(previewIn + "/new") << "queued, not copied yet";
 Job ruleJob{Action::Copy, {previewIn + "/first", previewIn + "/nested",
                            previewIn + "/different", previewIn + "/new"}, previewOut};
 FreezeLocalJob(ruleJob, previewOut);
 const auto ruleId = window->queue->Enqueue(ruleJob);
 if (!waitForQuestion(ruleId, "copyRulePreview")) return 2;
 rename((previewOut + "/first").c_str(), (previewOut + "/old").c_str());
 std::ofstream(previewOut + "/first") << "same before replacement";
 window->Lock();
 if (!detailButton || detailButton->Invoke() != B_OK) return 2;
 window->Unlock();
 if (!wait([&] {return !recentRows->IsHidden();})) return 2;
 window->Lock();
 auto *showRule = dynamic_cast<BButton *>(window->FindView("preview identical conflicts"));
 if (!showRule || showRule->IsHidden() || showRule->Invoke() != B_OK) return 2;
 window->Unlock();
 BWindow *ruleWindow = nullptr;
 std::map<std::string, std::string> observed;
 auto previewDisplays = [&](size_t expectedRows, const char *title = "Skip verified identical files") { return wait([&] {
   ruleWindow = nullptr;
   for (int i = 0; i < app.CountWindows(); ++i) {
     auto *candidate = app.WindowAt(i);
     if (candidate && !strcmp(candidate->Title(), title))
       ruleWindow = candidate;
   }
   if (!ruleWindow || !ruleWindow->Lock()) return false;
   auto *table = dynamic_cast<BColumnListView *>(ruleWindow->FindView("copy conflict preview rows"));
   observed.clear();
   for (int i = 0; table && i < table->CountRows(); ++i) {
     auto *row = table->RowAt(i);
     auto field = [&](int column) { return std::string(static_cast<BStringField *>(row->GetField(column))->String()); };
     const auto from = field(0), to = field(1);
     auto relative = from.substr(previewIn.size());
     if (to.size() >= relative.size() && to.compare(to.size()-relative.size(), relative.size(), relative)==0)
       observed.emplace(relative, field(2));
   }
   ruleWindow->Unlock();
   return observed.size() == expectedRows;
 }); };
 check(previewDisplays(3) && observed["/first"].find("Unknown:") == 0 &&
           observed["/nested/equal"] == "Verified identical" && observed["/different"] == "Different",
       "copy conflict preview checks only pending pairs, including nested content; a replaced identical file is unknown");
 if (!ruleWindow || !ruleWindow->Lock()) return 2;
 auto *closeRule = dynamic_cast<BButton *>(ruleWindow->FindView("cancel conflict preview"));
 if (!closeRule || closeRule->Invoke() != B_OK) return 2;
 BMessenger openPreview(ruleWindow);
 ruleWindow->Unlock();
 check(wait([&] {return !openPreview.IsValid();}) && window->queue->Busy() &&
           bytes(previewOut + "/different") == "abd" && bytes(previewIn + "/different") == "abc" &&
           access((previewOut + "/new").c_str(), F_OK) != 0,
       "closing the preview neither answers the conflict nor copies the remaining file");
 window->Lock();
 auto *skipRule = dynamic_cast<BButton *>(window->FindView("Skip"));
 auto *repeatRule = dynamic_cast<BCheckBox *>(window->FindView("repeat-conflict"));
 if (!skipRule || skipRule->IsHidden() || !repeatRule || repeatRule->Value() != B_CONTROL_OFF) return 2;
 repeatRule->SetValue(B_CONTROL_ON);
 skipRule->Invoke();
 window->Unlock();
 check(wait([&] {return window->queue->Report(ruleId) != nullptr;}) &&
           bytes(previewOut + "/different") == "abd" && bytes(previewOut + "/nested/equal") == "same content" &&
           bytes(previewOut + "/new") == "queued, not copied yet",
       "ordinary queue Skip still works after read-only rule preview");
 // Start a fresh job; prior manual Skip All must not carry over. Replace the
 // active verified destination while its preview is open, preserving its bytes.
 for (const auto &path : {previewIn, previewOut})
   std::ofstream(path + "/equal") << "equal standalone pair";
 Job applyJob{Action::Copy, {previewIn + "/first", previewIn + "/nested", previewIn + "/equal",
                             previewIn + "/different"}, previewOut};
 FreezeLocalJob(applyJob, applyJob.destination);
 const auto applyId = window->queue->Enqueue(applyJob);
 if (!waitForQuestion(applyId, "copyRulePreview")) return 2;
 window->Lock();
 const auto activeQuestion = window->conflicts.back().GetInt64("request", -1);
 const bool injected = window->queue->Answer(Decision::ApplyPreview, activeQuestion);
 showRule->Invoke();
 window->Unlock();
 check(!injected && previewDisplays(4) && observed["/first"] == "Verified identical" &&
           observed["/nested/equal"] == "Verified identical" && observed["/equal"] == "Verified identical" &&
           observed["/different"] == "Different",
       "only the displayed verified matches are eligible, not an ordinary conflict answer");
 if (rename((previewOut + "/first").c_str(), (previewOut + "/previous-first").c_str())) return 2;
 std::ofstream(previewOut + "/first") << bytes(previewIn + "/first");
 if (!ruleWindow || !ruleWindow->Lock()) return 2;
 auto *apply = dynamic_cast<BButton *>(ruleWindow->FindView("apply conflict preview"));
 if (!apply || !apply->IsEnabled() || apply->Invoke() != B_OK) return 2;
 ruleWindow->Unlock();
 char resolvedOut[B_PATH_NAME_LENGTH];
 if (!realpath(previewOut.c_str(), resolvedOut)) return 2;
 auto atConflict = [&](int64 job, int64 after, const char *leaf) {
   return wait([&] {
     const auto &event = window->conflicts.back();
     return event.GetInt64("operation", 0) == job && event.GetInt64("request", 0) > after &&
            event.GetString("path", "") == std::string(resolvedOut) + "/" + leaf;
   });
 };
 if (!atConflict(applyId, activeQuestion, "first")) return 2;
 window->Lock();
 skipRule->Invoke();
 window->Unlock();
 if (!atConflict(applyId, activeQuestion, "different")) return 2;
 window->Lock();
 auto *keepRule = dynamic_cast<BButton *>(window->FindView("Keep both"));
 if (!keepRule || keepRule->IsHidden() || keepRule->Invoke() != B_OK) return 2;
 window->Unlock();
 if (!wait([&] {return window->queue->Report(applyId) != nullptr;})) return 2;
 const auto rulePage = window->queue->Report(applyId)->details->Page(0, 50);
 std::set<std::string> appliedTo;
 bool manuallySkipped = false;
 for (const auto &row : rulePage.outcomes) {
   if (row.status == "skipped" && row.detail == "Skipped by verified-identical rule (SHA-256).")
     appliedTo.insert(row.source);
   if (row.source == previewIn + "/first" && row.status == "skipped" && row.detail.empty())
     manuallySkipped = true;
 }
 check(!rulePage.incomplete && manuallySkipped &&
           appliedTo == std::set<std::string>{previewIn + "/nested/equal", previewIn + "/equal"} &&
           bytes(previewOut + "/first") == "same before replacement" &&
           bytes(previewOut + "/previous-first") == bytes(previewIn + "/first") &&
           bytes(previewOut + "/equal") == bytes(previewIn + "/equal") &&
           bytes(previewOut + "/nested/equal") == bytes(previewIn + "/nested/equal") &&
           bytes(previewOut + "/different") == "abd" && bytes(previewOut + "/different (2)") == "abc" &&
           bytes(previewIn + "/different") == "abc",
       "Apply rechecks identity, skips only verified files including nested, and retains ordinary Keep both");
 // Exercise the distinct newer-destination action with different bytes, not a hash-equality rule.
 auto stamp = [](const std::string &path, time_t seconds) {
   const timespec times[2] = {{seconds, 0}, {seconds, 0}};
   return utimensat(AT_FDCWD, path.c_str(), times, 0) == 0;
 };
 Job newerJob{Action::Copy, {}, previewOut};
 for (std::string name : {"older-source", "replaced", "older-destination", "equal-time", "unavailable"}) {
   const auto from = previewIn + "/" + name, to = previewOut + "/" + name;
   std::ofstream(from) << "IN";
   std::ofstream(to) << "OUT";
   if (!stamp(from, 1700000100) || !stamp(to, name == "older-destination" ? 1700000000 :
                                              name == "equal-time" ? 1700000100 : 1700000200)) return 2;
   newerJob.sources.push_back(from);
 }
 FreezeLocalJob(newerJob, newerJob.destination);
 const auto newerId = window->queue->Enqueue(newerJob);
 if (!waitForQuestion(newerId, "copyRulePreview")) return 2;
 const auto absent = previewOut + "/unavailable";
 if (rename(absent.c_str(), (absent + ".aside").c_str())) return 2;
 window->Lock();
 auto *newerRule = dynamic_cast<BButton *>(window->FindView("preview newer destinations"));
 if (!newerRule || newerRule->IsHidden() || newerRule->Invoke() != B_OK) return 2;
 window->Unlock();
 check(previewDisplays(5, "Conflicts with newer destinations") &&
           observed["/older-source"] == "Destination newer" && observed["/replaced"] == "Destination newer" &&
           observed["/older-destination"] == "Source newer" && observed["/equal-time"] == "Same modification time" &&
           observed["/unavailable"].find("Unknown:") == 0,
       "newer rule compares destination against source and excludes missing observations");
 const auto replaced = previewOut + "/replaced";
 if (rename(replaced.c_str(), (replaced + ".aside").c_str()) ||
     rename((absent + ".aside").c_str(), absent.c_str())) return 2;
 std::ofstream(replaced) << "OUT";
 if (!stamp(replaced, 1700000200) || !ruleWindow || !ruleWindow->Lock()) return 2;
 apply = dynamic_cast<BButton *>(ruleWindow->FindView("apply conflict preview"));
 if (!apply || !apply->IsEnabled() || apply->Invoke() != B_OK) return 2;
 ruleWindow->Unlock();
 for (const char *name : {"replaced", "older-destination", "equal-time", "unavailable"}) {
   if (!atConflict(newerId, 0, name)) return 2;
   window->Lock();
   skipRule->Invoke();
   window->Unlock();
 }
 if (!wait([&] {return window->queue->Report(newerId) != nullptr;})) return 2;
 const auto newerPage = window->queue->Report(newerId)->details->Page(0, 50);
 std::set<std::string> skippedNewer;
 bool newerBytesIntact = true;
 for (const auto &row : newerPage.outcomes) {
   if (row.status == "skipped" && row.detail == "Skipped by newer-destination rule.")
     skippedNewer.insert(row.source);
   newerBytesIntact &= bytes(row.source) == "IN" && bytes(row.destination) == "OUT";
 }
 check(!newerPage.incomplete && newerPage.outcomes.size() == 5 && newerBytesIntact &&
           skippedNewer == std::set<std::string>{previewIn + "/older-source"},
       "only a displayed and still-current newer destination is skipped by the rule");
 const auto repeatJob = window->queue->Enqueue(newerJob);
 check(atConflict(repeatJob, 0, "older-source"), "newer-destination consent does not survive the copy job");
 window->Lock();
 auto *abortNewer = dynamic_cast<BButton *>(window->FindView("Abort"));
 if (!abortNewer || abortNewer->Invoke() != B_OK) return 2;
 window->Unlock();
 if (!wait([&] {return window->queue->Report(repeatJob) != nullptr;})) return 2;
 // Use both directions through the size menu. A zero-byte file is known;
 // equal sizes, including two empty files, never authorize a skip.
 for (bool smaller : {false, true}) {
   Job sizeJob{Action::Copy, {}, previewOut};
   const char *direction = smaller ? "Destination smaller" : "Destination larger";
   const char *shorter = "", *longer = "XYZ";
   const char *matchSource = smaller ? longer : shorter;
   const char *matchTarget = smaller ? shorter : longer;
   struct Fixture { const char *name, *source, *target; };
   const Fixture fixtures[] = {{"size-match", matchSource, matchTarget}, {"size-other", matchTarget, matchSource},
                               {"size-equal", "A", "B"}, {"size-empty", "", ""},
                               {"size-stale", matchSource, matchTarget}};
   for (const auto &fixture : fixtures) {
     const auto from = previewIn + "/" + fixture.name;
     std::ofstream(from) << fixture.source;
     std::ofstream(previewOut + "/" + fixture.name) << fixture.target;
     sizeJob.sources.push_back(from);
   }
   FreezeLocalJob(sizeJob, sizeJob.destination);
   const auto sizeId = window->queue->Enqueue(sizeJob);
   if (!atConflict(sizeId, 0, "size-match")) return 2;
   window->Lock();
   auto *bar = dynamic_cast<BMenuBar *>(window->FindView("preview size menu"));
   if (!bar || bar->IsHidden()) return 2;
   auto *pick = bar->SubmenuAt(0)->ItemAt(smaller ? 1 : 0);
   if (!pick || static_cast<BInvoker *>(pick)->Invoke() != B_OK) return 2;
   window->Unlock();
   check(previewDisplays(5, smaller ? "Conflicts with smaller destinations" : "Conflicts with larger destinations") &&
             observed["/size-match"] == direction && observed["/size-stale"] == direction &&
             observed["/size-other"] == (smaller ? "Destination larger" : "Destination smaller") &&
             observed["/size-equal"] == "Same size" && observed["/size-empty"] == "Same size",
         "size preview distinguishes both directions, equal lengths and known empty files");
   std::ofstream(previewOut + "/size-stale", std::ios::app) << "!";
   if (!ruleWindow || !ruleWindow->Lock()) return 2;
   apply = dynamic_cast<BButton *>(ruleWindow->FindView("apply conflict preview"));
   if (!apply || !apply->IsEnabled() || apply->Invoke() != B_OK) return 2;
   ruleWindow->Unlock();
   for (const char *name : {"size-other", "size-equal", "size-empty", "size-stale"}) {
     if (!atConflict(sizeId, 0, name)) return 2;
     window->Lock();
     skipRule->Invoke();
     window->Unlock();
   }
   if (!wait([&] { return window->queue->Report(sizeId) != nullptr; })) return 2;
   const auto page = window->queue->Report(sizeId)->details->Page(0, 10);
   const char *reason = smaller ? "Skipped by smaller-destination rule." : "Skipped by larger-destination rule.";
   std::set<std::string> credited;
   for (const auto &row : page.outcomes)
     if (row.status == "skipped" && row.detail == reason) credited.insert(row.source);
   check(!page.incomplete && page.outcomes.size() == 5 &&
             credited == std::set<std::string>{previewIn + "/size-match"} &&
             bytes(previewOut + "/size-match") == (smaller ? "" : "XYZ") &&
             bytes(previewIn + "/size-match") == (smaller ? "XYZ" : "") &&
             bytes(previewOut + "/size-equal") == "B" && bytes(previewIn + "/size-equal") == "A",
         "size rule credits only the still-current match and leaves files unchanged");
 }
 // Keep both is a separate preview decision. Occupy the old suggestion,
 // replace a later target, and remove another while the snapshot is open.
 Job keepJob{Action::Copy, {}, previewOut};
 for (const char *name : {"keep.txt", "replaced.txt", "vanished.txt", "later.txt"}) {
   const auto from = previewIn + "/" + name, to = previewOut + "/" + name;
   std::ofstream(from) << "incoming";
   std::ofstream(to) << "existing";
   if (!stamp(from, 1700000100) || !stamp(to, 1700000200)) return 2;
   keepJob.sources.push_back(from);
 }
 const std::string treeName = "/keep-type-change", childName = treeName + "/child";
 for (const auto &parent : {previewIn, previewOut}) {
   if (mkdir((parent + treeName).c_str(), 0700)) return 2;
   std::ofstream(parent + childName) << "regular file before preview";
   if (!stamp(parent + childName, parent == previewIn ? 1700000100 : 1700000200)) return 2;
 }
 keepJob.sources.push_back(previewIn + treeName);
 FreezeLocalJob(keepJob, keepJob.destination);
 window->Lock();
 window->copySound = true;
 window->Unlock();
 const auto beepsBeforePartial = completionBeeps.load();
 const auto keepId = window->queue->Enqueue(keepJob);
 if (!atConflict(keepId, 0, "keep.txt")) return 2;
 window->Lock();
 newerRule->Invoke();
 window->Unlock();
 if (!previewDisplays(5, "Conflicts with newer destinations") || observed[childName] != "Destination newer") return 2;
 std::ofstream(previewOut + "/keep (2).txt") << "occupied during preview";
 const auto changedTarget = previewOut + "/replaced.txt";
 if (rename(changedTarget.c_str(), (changedTarget + ".original").c_str()) ||
     unlink((previewOut + "/vanished.txt").c_str())) return 2;
 for (const auto &parent : {previewIn, previewOut}) {
   if (unlink((parent + childName).c_str()) || mkdir((parent + childName).c_str(), 0700)) return 2;
 }
 std::ofstream(previewIn + childName + "/unexpected") << "not part of the preview";
 std::ofstream(changedTarget) << "existing";
 if (!stamp(changedTarget, 1700000200) || !ruleWindow->Lock()) return 2;
 auto *keepMatches = dynamic_cast<BButton *>(ruleWindow->FindView("keep both conflict preview"));
 if (!keepMatches || !keepMatches->IsEnabled() || keepMatches->Invoke() != B_OK) return 2;
 ruleWindow->Unlock();
 for (const char *name : {"replaced.txt", "vanished.txt", "keep-type-change/child"}) {
   if (!atConflict(keepId, 0, name)) return 2;
   window->Lock();
   skipRule->Invoke();
   window->Unlock();
 }
 if (!wait([&] { return window->queue->Report(keepId) != nullptr; })) return 2;
 const auto keepPage = window->queue->Report(keepId)->details->Page(0, 10);
 std::set<std::string> keptDestinations;
 for (const auto &row : keepPage.outcomes)
   if (row.status == "copied" && row.detail.find("Kept both by rule: Destination newer.") != std::string::npos)
     keptDestinations.insert(row.destination);
 const auto keptFirst = std::string(resolvedOut) + "/keep (3).txt", keptLater = std::string(resolvedOut) + "/later (2).txt";
 check(!keepPage.incomplete && keepPage.outcomes.size() == 6 &&
           access((previewOut + childName + "/unexpected").c_str(), F_OK) != 0 &&
           keptDestinations == std::set<std::string>{keptFirst, keptLater} &&
           bytes(keptFirst) == "incoming" && bytes(keptLater) == "incoming" &&
           bytes(previewOut + "/keep.txt") == "existing" && bytes(previewOut + "/later.txt") == "existing" &&
           bytes(previewOut + "/keep (2).txt") == "occupied during preview" &&
           bytes(changedTarget) == "existing" && access((previewOut + "/vanished.txt").c_str(), F_OK) != 0,
       "Keep both publishes only approved current pairs at free names and reports actual destinations");
 check(beepsBeforePartial == 0 && completionBeeps == 0,
       "default off and partially copied selection with skipped entries remain silent");
 auto awaitSoundJob = [&](int64 id) {
   return wait([&] {
     return std::any_of(window->completed.begin(), window->completed.end(),
                        [id](const BMessage &event) { return event.GetInt64("operation", 0) == id; });
   });
 };
 auto runSoundJob = [&](Action action, std::vector<std::string> paths) {
   Job request{action, paths, root + "/out"};
   FreezeLocalJob(request, request.destination);
   return awaitSoundJob(window->queue->Enqueue(request));
 };
 const auto songA = root + "/in/song-A", songB = root + "/in/song-B";
 std::ofstream(songA) << "A";
 std::ofstream(songB) << "B";
 check(runSoundJob(Action::Copy, {songA, songB}) && completionBeeps == 1 &&
       bytes(root + "/out/song-A") == "A" && bytes(root + "/out/song-B") == "B",
       "two real files, one completion beep; missing audio output does not fail the copy");
 const auto moving = root + "/in/move-only";
 std::ofstream(moving) << "move";
 check(runSoundJob(Action::Move, {moving}) && completionBeeps == 1 &&
       bytes(root + "/out/move-only") == "move", "successful move stays silent");
 check(runSoundJob(Action::Delete, {root + "/out/move-only"}) && completionBeeps == 1 &&
       access((root + "/out/move-only").c_str(), F_OK) != 0, "successful delete stays silent");
 const auto cancelSoundId = window->queue->Enqueue(job(0, 551));
 check(waitForQuestion(cancelSoundId) && completionBeeps == 1 &&
       window->queue->CancelOperation(cancelSoundId) && awaitSoundJob(cancelSoundId) &&
       completionBeeps == 1, "waiting at a conflict and cancelling do not play sound");
 const auto vanished = root + "/in/no-longer-here";
 std::ofstream(vanished) << "gone";
 Job lost{Action::Copy, {vanished}, root + "/out"};
 FreezeLocalJob(lost, lost.destination);
 unlink(vanished.c_str());
 check(awaitSoundJob(window->queue->Enqueue(lost)) && completionBeeps == 1 &&
       access((root + "/out/no-longer-here").c_str(), F_OK) != 0,
       "failed copy does not play sound");

 // Only newly delivered problems prompt. Old reports and routine completions
 // remain inspectable without becoming new dialogs.
 auto dialog = [&](const char *title) -> BWindow * {
   for (int32 i = 0; i < app.CountWindows(); ++i) {
     auto *candidate = app.WindowAt(i);
     if (candidate && !strcmp(candidate->Title(), title)) return candidate;
   }
   return nullptr;
 };
 window->Lock();
 window->queue->SetPopupFeedback(true);
 window->queue->PresentEvent(moveDone);
 check(!dialog("Listi: Notice"), "changing mode and successful completion do not replay notices");
 window->queue->ErrorInfo("First explicit open failed");
 window->Unlock();
 auto feedbackAction = [&](const char *title, const char *expected, const char *action) {
   auto *shown = dialog(title);
   if (!shown || !shown->Lock()) return false;
   auto *text = dynamic_cast<BTextView *>(shown->FindView("feedback text"));
   auto *button = dynamic_cast<BButton *>(shown->FindView(action));
   const bool matched = text && strstr(text->Text(), expected) && button && button->Invoke() == B_OK;
   shown->Unlock();
   return matched;
 };
 // Keep the first dialog visible while another failure and a newer warning
 // arrive. Its Dismiss button must only acknowledge the bound older notice.
 if (!wait([&] { return dialog("Listi: Notice") != nullptr; })) return 2;
 window->Lock();
 BMessage newerError(kFileErrorSelected);
 newerError.AddString("error", "Second explicit open failed");
 window->queue->PresentEvent(newerError);
 window->queue->PresentEvent(retained);
 window->Unlock();
 check(wait([&] { return feedbackAction("Listi: Notice", "First explicit open failed", "Dismiss notice"); }) &&
       wait([&] { return feedbackAction("Listi: Notice", "Second explicit open failed", "Dismiss notice"); }) &&
       wait([&] { return !dialog("Listi: Notice"); }),
       "queued errors retain their own dialogs and exact dismissals; warnings do not interrupt");
 window->Lock();
 window->queue->SetSeparateWindow(true);
 window->Unlock();
 const auto beforeDialog = bytes(destination);
 const auto dialogJob = window->queue->Enqueue(job(0, 557));
 if (!waitForQuestion(dialogJob)) return 2;
 const auto previewRequest = window->queue->PendingDecision();
 check(wait([&] { return feedbackAction("Listi: Decision", "item0", "Preview identical files…"); }) &&
       wait([&] {
         auto *preview = dialog("Skip verified identical files");
         if (!preview || !preview->Lock()) return false;
         auto *close = dynamic_cast<BButton *>(preview->FindView("cancel conflict preview"));
         const bool closing = close && close->Invoke() == B_OK;
         preview->Unlock();
         return closing;
       }) && wait([&] { return !dialog("Skip verified identical files"); }) &&
       previewRequest && previewRequest == window->queue->PendingDecision(),
       "detached Operations: closing the popup's rule preview leaves its same request pending");
 check(wait([&] { return feedbackAction("Listi: Decision", "item0", "Skip"); }) &&
       awaitSoundJob(dialogJob) && !window->queue->PendingDecision() &&
       bytes(destination) == beforeDialog,
       "popup Skip answers only the waiting conflict and leaves its destination unchanged");
 const auto cancelDialogJob = window->queue->Enqueue(job(0, 558));
 if (!waitForQuestion(cancelDialogJob)) return 2;
 window->Lock();
 const auto currentRequest = window->queue->PendingDecision();
 window->queue->ShowDecision(currentRequest);
 auto *decisionWindow = dialog("Listi: Decision");
 const bool closePosted = decisionWindow && decisionWindow->PostMessage(B_QUIT_REQUESTED) == B_OK;
 window->Unlock();
 check(closePosted && awaitSoundJob(cancelDialogJob) &&
       !window->queue->Answer(Decision::Replace, currentRequest) && bytes(destination) == beforeDialog,
       "closing the actual decision dialog aborts that request without replacing the destination");
 const auto failedPopupJob = window->queue->Enqueue(lost);
 check(awaitSoundJob(failedPopupJob) && wait([&] {
     return feedbackAction("Listi: Notice", "no-longer-here", "Dismiss notice");
   }) && wait([&] { return !dialog("Listi: Notice"); }) && window->queue->Report(failedPopupJob),
   "final failure prompts once and keeps its operation report after dismissal");
 window->Lock();
 window->queue->SetPopupFeedback(false);
 window->queue->SetSeparateWindow(false);
 window->Unlock();
 const auto shutdownJob = window->queue->Enqueue(job(0, 402));
 check(waitForQuestion(shutdownJob), "shutdown fixture is genuinely waiting at conflict");
 window->Lock();
 clearReports->Invoke();
 window->Unlock();
 check(wait([&] { return !window->queue->Report(historyIds.back()); }) &&
           window->queue->Busy(),
       "clearing finished reports leaves the current waiting conflict intact");
 auto start=system_time();window->Lock();window->Quit();check(system_time()-start<2000000,"queue destruction releases blocked conflict without UI-thread deadlock");
 clean(root);std::cout<<checks<<" checks, "<<failures<<" failures"<<std::endl;return failures?1:0;
}
