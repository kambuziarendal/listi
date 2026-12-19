// SPDX-License-Identifier: MIT
// Platform doubles for folder-playback-cancel.py. The real owner runs one
// message at a time; UI changes happen on a separate thread during a read.
#include "PlaybackPolicy.h"
#include "VideoFrameTime.h"
#include <cassert>
#include <cstdio>
#include <fcntl.h>
#include <functional>
#include <future>
#include <chrono>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>
#include <sys/stat.h>
#include <thread>
using int32 = int;
using uint32 = unsigned;
using bigtime_t = int64_t;
constexpr int B_OK=0, B_READ_ONLY=0, B_MEDIA_SEEK_CLOSEST_BACKWARD=0;
constexpr int B_MEDIA_RAW_VIDEO=1, B_MEDIA_ENCODED_VIDEO=2;
constexpr int B_MEDIA_RAW_AUDIO=3, B_MEDIA_ENCODED_AUDIO=4;
static bigtime_t now=1;
static bigtime_t system_time() { return now; }
static int generation;
static std::function<void(int)> onDrop;
struct BBitmap {
  int source=generation, number=0;
  ~BBitmap() { if (onDrop) onDrop(number); }
};
struct BHandler {};
struct BMessage { uint32 what; explicit BMessage(uint32 w):what(w) {} };
struct ReadWorker {
  explicit ReadWorker(const char*) {}
  virtual ~ReadWorker()=default;
  virtual void MessageReceived(BMessage*) {}
};
static ReadWorker* owner;
static uint32 message;
static bool StartReadWorker(ReadWorker*& w) { owner=w; return true; }
static void RetireReadWorker(ReadWorker*& w) { delete w; w=owner=nullptr; message=0; }
struct BMessenger {
  explicit BMessenger(ReadWorker* =nullptr) {}
  int SendMessage(BMessage* m,BHandler*,int) { message=m->what; return B_OK; }
};
static void dispatch() {
  assert(owner && message);
  BMessage m(message);
  message=0;
  owner->MessageReceived(&m);
}
struct media_video_display_info {};
struct media_format {
  int type;
  struct { struct { media_video_display_info display; double field_rate; } raw_video; } u;
};
static bool sound, audioOnly;
static int reads, lookups;
static std::function<void()> onLookup, onRead, onFourth, onFrame, onOpen, onShutdown;
static std::string openedPath;
static int unmuted;
struct BFile {
  int SetTo(const char* path,int) {
    ++generation;
    openedPath=path;
    return B_OK;
  }
  int GetStat(struct stat*) { return B_OK; }
  void Unset() {}
};
struct BMediaTrack {
  int type;
  int EncodedFormat(media_format* f) { f->type=type; return B_OK; }
  int64_t Duration() { return 20000000; }
  int SeekToTime(bigtime_t*,int) { return B_OK; }
  int CurrentFrame() { if (reads==2 && onFrame) onFrame(); return reads; }
};
struct BMediaFile {
  BMediaTrack video{B_MEDIA_RAW_VIDEO},audio{B_MEDIA_RAW_AUDIO};
  explicit BMediaFile(BFile*) {}
  int InitCheck() { return B_OK; }
  int CountTracks() { return sound && !audioOnly ? 2 : 1; }
  BMediaTrack* TrackAt(int i) { return i || audioOnly ? &audio : &video; }
  void ReleaseTrack(BMediaTrack*) {}
};
namespace Inspector {
bool DecodeVideoFormat(BMediaTrack&,media_format&) { return true; }
std::unique_ptr<BBitmap> ReadVideoFrame(BMediaTrack&,media_video_display_info,bigtime_t* time) {
  *time=reads++*100000;
  if (reads==3 && onRead) onRead();
  if (reads==4 && onFourth) onFourth();
  auto bitmap=std::make_unique<BBitmap>();
  bitmap->number=reads;
  return bitmap;
}
}
namespace Listi {
struct AudioOutputError : std::runtime_error { using std::runtime_error::runtime_error; };
struct SpokenPart { std::string path, stamp; };
std::string MusicFileStamp(const struct stat&) { return "stamp"; }
bool SameSpokenFile(const SpokenPart&) {
  if (++lookups==2 && onLookup) onLookup();
  return true;
}
static std::shared_ptr<std::atomic_bool> token;
struct SpokenPlayback {
  std::shared_ptr<std::atomic_bool> own;
  SpokenPlayback(const SpokenPart&,int64_t,int64_t,bool muted) {
    assert(muted);
    token=own=std::make_shared<std::atomic_bool>(false);
    if (onOpen) onOpen();
  }
  ~SpokenPlayback() {
    *own=true;
    if (onShutdown) onShutdown();
  }
  auto Cancellation() const { return own; }
  void Pause(bool paused) { if (!paused) unmuted=generation; }
  bool Failed() const { return false; }
  bool Ended() const { return false; }
  int64_t PositionMs() const { return now/1000; }
  int64_t DurationMs() const { return 20000; }
};
}
// One owner serializes decoding. Queue a burst while its old request is
// still in flight, including an ABA restart with identical path and stamp.
template<class Session> void rapidChanges() {
  using namespace Listi;
  enum Stage { opening, checking, decoding, lateError, shuttingDown };
  enum Outcome { stop, different, sameFile };
  for (auto stage : {opening,checking,decoding,lateError,shuttingDown}) {
    for (auto outcome : {stop,different,sameFile}) {
      sound=true;
      audioOnly=false;
      generation=unmuted=reads=lookups=0;
      now=1;
      bool fired=false;
      std::shared_ptr<std::atomic_bool> old;
      Session session;
      auto burst=[&] {
        assert(!fired);
        fired=true;
        old=token;
        std::thread ui([&] {
          for (int i=0;i<32;++i) {
            session.Start({"skip"+std::to_string(i),"stamp"},0,i%2);
            if (i%3==0) session.Stop();
          }
          session.Stop();
          session.Stop();
          if (outcome!=stop)
            session.Start({outcome==sameFile ? "A" : "B","stamp"},0,false);
        });
        ui.join();
        if (stage!=opening) assert(old->load());
        if (stage==lateError) throw std::runtime_error("old decoder failed");
      };
      if (stage==opening) onOpen=burst;
      if (stage==checking) onLookup=burst;
      if (stage==decoding || stage==lateError) onRead=burst;
      if (stage==shuttingDown) onShutdown=burst;
      session.Start({"A","stamp"},0,false);
      dispatch();
      if (!fired) {
        assert(session.Poll().ready && unmuted==1);
        now=5000001;
        if (stage==shuttingDown) session.Start({"superseded","stamp"},0,false);
        dispatch();
      }
      onOpen=onLookup=onRead=onShutdown=nullptr;
      assert(fired && message && old->load() && generation==1);
      if (stage==opening || stage==checking) assert(unmuted==0);
      auto clear=[&] {
        auto f=session.Poll();
        assert(!f.ready && !f.picture && !f.ended && !f.failed && !f.skip && f.error.empty());
      };
      clear();
      reads=lookups=0;
      now=1;
      dispatch();
      if (outcome==stop) {
        clear();
        dispatch();
        clear();
        assert(generation==1);
        continue;
      }
      assert(generation==2 && unmuted==2 && openedPath==(outcome==sameFile ? "A" : "B"));
      const auto current=token;
      assert(current!=old && !current->load());
      *old=true;
      for (int tick=0;tick<3;++tick) {
        auto f=session.Poll();
        assert(f.ready && f.picture && f.picture->source==2 && f.error.empty());
        assert(!f.ended && !f.failed && !f.skip && !current->load());
        dispatch();
      }
      session.Stop();
      assert(current->load());
      dispatch();
      clear();
      assert(generation==2);
    }
  }
  puts("PASS 15 bursts: 32 replacements each, stops, same-file restart, late error and shutdown");
}
// Poll during decoding queues another update without fetching frame 2.
// Block its final release and see if UI access needs that destructor.
template<class Session> bool delayedPoll() {
  using namespace std::chrono;
  bool ok=true;
  for (int action=0;action<3;++action) {
    sound=true;
    audioOnly=false;
    generation=reads=lookups=0;
    now=1;
    Session session;
    session.Start({"A","stamp"},0,false);
    dispatch();
    auto first=session.Poll();
    assert(first.picture && first.picture->number==1);
    onRead=[&]{ assert(session.Poll().picture==first.picture); };
    now=100001;
    dispatch();
    onRead=nullptr;
    assert(message && reads==3);
    std::promise<void> entered,release,done;
    auto blocked=entered.get_future();
    auto resume=release.get_future();
    auto complete=done.get_future();
    int drops=0;
    long elapsed=0;
    onDrop=[&](int n) {
      if (n!=2) return;
      ++drops;
      entered.set_value();
      resume.wait();
    };
    now=200001;
    std::thread worker([]{dispatch();});
    blocked.wait();
    std::thread ui([&] {
      auto start=steady_clock::now();
      if (action==0) {
        auto f=session.Poll();
        assert(f.picture && f.picture->number==3);
      } else {
        if (action==1) session.Stop();
        else session.Start({"B","stamp"},0,false);
        assert(!session.Poll().picture && Listi::token->load());
      }
      elapsed=duration_cast<microseconds>(steady_clock::now()-start).count();
      done.set_value();
    });
    bool free=complete.wait_for(milliseconds(150))==std::future_status::ready;
    release.set_value();
    worker.join();
    ui.join();
    onDrop=nullptr;
    assert(drops==1 && first.picture->number==1);
    if (action) {
      dispatch();
      auto current=session.Poll();
      if (action==1) assert(!current.picture && !current.ready);
      else assert(current.picture && current.picture->source==2);
    }
    printf("delayed Poll action=%d free=%d ui_us=%ld drops=%d\n",action,free,elapsed,drops);
    ok &= free;
  }
  // Cancel after the decoder has moved on but before the next publication.
  for (bool replace : {false,true}) {
    generation=reads=lookups=0;
    now=1;
    Session session;
    session.Start({"A","stamp"},0,false);
    dispatch();
    session.Poll();
    onRead=[&]{ assert(session.Poll().picture->number==1); };
    now=100001;
    dispatch();
    onRead=nullptr;
    const auto ui=std::this_thread::get_id();
    int drops=0;
    onDrop=[&](int n) {
      if (n==2) {
        assert(std::this_thread::get_id()!=ui);
        ++drops;
      }
    };
    std::promise<void> decoding,resume;
    auto gate=resume.get_future();
    onFourth=[&]{ decoding.set_value(); gate.wait(); };
    now=200001;
    std::thread worker([&]{ dispatch(); dispatch(); });
    decoding.get_future().wait();
    if (replace) session.Start({"B","stamp"},0,false);
    else session.Stop();
    assert(Listi::token->load() && !session.Poll().picture);
    resume.set_value();
    worker.join();
    onFourth=nullptr;
    onDrop=nullptr;
    assert(drops==1);
    auto frame=session.Poll();
    assert(replace ? frame.picture && frame.picture->source==2 : !frame.picture);
  }
  puts("PASS unread frame retired on worker during stop and replacement");
  return ok;
}
template<class Session> int exercise() {
  using namespace Listi;
  int errors=0;
  enum Stage { lookup, avRead, silentRead, normal, audioLookup, frameNumber };
  for (bool replace : {false,true}) for (auto stage : {lookup,avRead,silentRead,normal,audioLookup,frameNumber}) {
    sound=stage!=silentRead;
    audioOnly=stage==audioLookup;
    reads=lookups=0;
    now=1;
    Session session;
    auto change=[&] {
      std::thread ui([&] {
        if (replace) session.Start({"new","stamp"},0,false);
        else session.Stop();
      });
      ui.join();
      if (sound && !token->load()) {
        printf("FAIL late audio cancellation stage=%d replace=%d\n",stage,replace);
        ++errors;
      }
    };
    onLookup=onRead=onFrame=nullptr;
    if (stage==lookup || audioOnly) onLookup=change;
    if (stage==frameNumber) onFrame=change;
    if (stage==avRead || stage==silentRead) onRead=change;
    session.Start({"old","stamp"},0,false);
    dispatch();
    if (stage!=lookup && !audioOnly) {
      assert(session.Poll().ready && reads==2);
      now=5000001;
      dispatch();
      if (stage==normal) {
        assert(reads>3 && session.Poll().ready && !token->load());
        continue;
      }
      const int expected=stage==frameNumber ? 2 : 3;
      if (reads!=expected) {
        printf("FAIL extra video reads=%d audio=%d replace=%d\n",reads-expected,sound,replace);
        ++errors;
      }
    }
    assert(!session.Poll().ready);
    onLookup=onRead=onFrame=nullptr;
    reads=lookups=0;
    now=1;
    dispatch();
    assert(session.Poll().ready==replace);
    if (replace && sound) assert(!token->load());
  }
  if (!errors) puts("PASS 12 cases: stop/replacement during audio and AV lookup, frame number, AV/silent read, normal catch-up");
  if (!errors) rapidChanges<Session>();
  return errors!=0 || !delayedPoll<Session>();
}
