// SPDX-License-Identifier: MIT
#pragma once
#include "ApplicationServices.h"
#include "MediaArchive.h"
#include "ReadWorker.h"
#include <memory>

namespace Listi {
// No BView, media handle, worker callback or scan ticket crosses into storage.
// A retired reader may skip pending work. Once started, saves commit atomically.
struct ArchiveRequest {
  MediaSnapshot snapshot;
  std::string source;
  std::vector<MediaSnapshot> saved;
  bool failed = false;
  std::atomic<bool> done{false};
};
class MediaArchiveWorker final : public ReadWorker {
public:
  static constexpr uint32 run = 'msav';
  explicit MediaArchiveWorker(std::shared_ptr<ArchiveRequest> job)
      : ReadWorker("saved media lists"), request(std::move(job)) {}
  void MessageReceived(BMessage* m) override {
    if (m->what!=run) return BLooper::MessageReceived(m);
    try {
      const std::string file=SettingsPath("Listi_media_lists_v1.sqlite3").String();
      if (file.empty() || file.front()!='/') throw std::runtime_error("No private settings");
      if (request->source.empty())
        request->saved=LoadMediaSnapshots(file,request->snapshot.kind);
      else SaveMediaSnapshot(file,request->source,request->snapshot);
    } catch (...) { request->failed=true; }
    request->done.store(true);
  }
private:
  std::shared_ptr<ArchiveRequest> request;
};
}
