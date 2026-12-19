// SPDX-License-Identifier: MIT
#pragma once
#include "FolderMedia.h"
#include "PlaybackPolicy.h"
#include "ReadWorker.h"
#include <Messenger.h>
#include <mutex>

namespace Listi {
// Media Kit may block even when stopping a local file. One worker owns the
// decoder and output for the lifetime of this player, never the window lock.
class FolderPlaybackSession {
public:
  struct Frame {
    std::shared_ptr<BBitmap> picture;
    std::string error;
    int64_t position = 0, duration = 0;
    bool ready = false, video = false, ended = false, failed = false, skip = false;
  };

  ~FolderPlaybackSession() {
    Stop();
    mailbox.reset();  // The owner releases any unread frame on retirement.
    RetireReadWorker(worker);
  }

  void Start(const SpokenPart& part, int64_t position, bool paused) {
    if (!worker) {
      worker = new Owner(mailbox);
      if (!StartReadWorker(worker)) throw AudioOutputError("Cannot start playback worker");
      target = BMessenger(worker);
    }
    auto request = std::make_shared<Request>(Request{part, position});
    {
      std::lock_guard<std::mutex> guard(mailbox->lock);
      mailbox->Cancel();
      mailbox->wanted = std::move(request);
      mailbox->paused = paused;
      mailbox->current = false;
    }
    Wake();
  }

  void Stop() {
    if (!worker) return;
    {
      std::lock_guard<std::mutex> guard(mailbox->lock);
      mailbox->Cancel();
      mailbox->wanted.reset();
      mailbox->current = false;
    }
    Wake();
  }

  void Pause(bool paused) {
    {
      std::lock_guard<std::mutex> guard(mailbox->lock);
      mailbox->paused = paused;
    }
    Wake();
  }

  Frame Poll() {
    Wake();
    std::lock_guard<std::mutex> guard(mailbox->lock);
    return mailbox->current ? mailbox->frame : Frame{};
  }

private:
  struct Request {
    SpokenPart part;
    int64_t position;
  };
  struct Mailbox {
    std::mutex lock;
    std::shared_ptr<const Request> wanted;
    Frame frame;
    // Invalidate immediately, but never destroy an unread bitmap on the UI.
    bool current = false;
    bool paused = false;
    std::atomic<bool> queued{false};
    std::shared_ptr<std::atomic_bool> cancel;
    void Cancel() {
      if (cancel) *cancel = true;
      cancel.reset();
    }
  };
  static constexpr uint32 update = 'fmuP';
  class Owner final : public ReadWorker {
  public:
    explicit Owner(std::shared_ptr<Mailbox> box)
        : ReadWorker("Folder playback"), box(std::move(box)) {}

    void MessageReceived(BMessage* msg) override {
      if (msg->what != update) {
        ReadWorker::MessageReceived(msg);
        return;
      }
      box->queued = false;
      std::shared_ptr<const Request> request;
      std::shared_ptr<BBitmap> discarded;
      {
        std::lock_guard<std::mutex> guard(box->lock);
        request = box->wanted;
        if (!box->current) discarded = std::move(box->frame.picture);
      }
      discarded.reset();
      Frame frame;
      try {
        if (request != active) {
          media.reset();
          active = request;
          if (!active || !Accept(nullptr)) return;
          // Open muted: a request replaced during open must never emit audio.
          media = std::make_unique<FolderMedia>(active->part, active->position, true);
          paused = true;
        }
        if (!media) return;
        // Opening can outlive a replacement. Do not start another potentially
        // blocking filesystem check for a stream the window has discarded.
        if (!Accept(media.get())) {
          media.reset();
          return;
        }
        if (!SameSpokenFile(active->part) || media->Failed()) {
          frame.failed = true;
        } else {
          {
            std::lock_guard<std::mutex> guard(box->lock);
            if (active != box->wanted || !embeddedPlaybackEnabled) return;
            if (paused != box->paused) {
              paused = box->paused;
              media->Pause(paused);
            }
          }
          media->UpdatePicture();
          frame.ready = true;
          frame.video = media->HasVideo();
          frame.picture = media->Picture();
          frame.position = media->PositionMs();
          frame.duration = media->DurationMs();
          frame.ended = media->Ended();
        }
      } catch (const AudioOutputError& e) {
        frame.error = e.what();
      } catch (const std::exception& e) {
        frame.error = media ? e.what() : "Cannot play this file";
        frame.skip = !media;
      }
      if (frame.failed || !frame.error.empty()) media.reset();
      std::lock_guard<std::mutex> guard(box->lock);
      if (active == box->wanted) {
        // The previous frame can be the last owner of a server bitmap.
        // Swap it into the local frame, destroyed after the lock guard.
        std::swap(box->frame, frame);
        box->current = true;
      }
    }
  private:
    bool Accept(const FolderMedia* opened) const {
      std::lock_guard<std::mutex> guard(box->lock);
      if (active != box->wanted || !embeddedPlaybackEnabled) return false;
      // Publish cancellation before SameSpokenFile can block. A replacement
      // must never acquire the previous stream's token.
      if (opened) box->cancel = opened->Cancellation();
      return true;
    }
    std::shared_ptr<Mailbox> box;
    std::shared_ptr<const Request> active;
    std::unique_ptr<FolderMedia> media;
    bool paused = true;
  };

  void Wake() {
    if (!worker || mailbox->queued.exchange(true)) return;
    BMessage pulse(update);
    if (target.SendMessage(&pulse, static_cast<BHandler*>(nullptr), 0) != B_OK)
      mailbox->queued = false;
  }
  std::shared_ptr<Mailbox> mailbox = std::make_shared<Mailbox>();
  ReadWorker* worker = nullptr;
  BMessenger target;
};
}
