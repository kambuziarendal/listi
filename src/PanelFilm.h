// SPDX-License-Identifier: MIT
#pragma once
#include "MediaFilm.h"
#include "AlbumRows.h"
#include "MusicRecognitionStore.h"
#include "ReadWorker.h"
#include <Bitmap.h>
#include <ListView.h>
#include <MenuItem.h>
#include <PopUpMenu.h>
#include <StringItem.h>
#include <Window.h>
#include <algorithm>
#include <deque>

namespace Listi {
class FilmTrack final : public BStringItem {
public:
  explicit FilmTrack(const char* label) : BStringItem(label) {}
  std::unique_ptr<BBitmap> image;
  bool attempted = false;
  void Update(BView* view, const BFont* font) override {
    BStringItem::Update(view,font);
    SetHeight(std::max(Height(),66.f));
    SetWidth(Width()+100);
  }
  void DrawItem(BView* view, BRect rect, bool) override {
    view->PushState();
    view->SetHighColor(ui_color(IsSelected()?B_LIST_SELECTED_BACKGROUND_COLOR:B_LIST_BACKGROUND_COLOR));
    view->FillRect(rect);
    if (image) {
      auto b=image->Bounds();
      float scale=std::min(90.f/(b.Width()+1),60.f/(b.Height()+1));
      view->DrawBitmap(image.get(),b,BRect(rect.left+3,rect.top+3,
          rect.left+3+b.Width()*scale,rect.top+3+b.Height()*scale));
    }
    view->SetHighColor(ui_color(IsSelected()?B_LIST_SELECTED_ITEM_TEXT_COLOR:B_LIST_ITEM_TEXT_COLOR));
    view->SetDrawingMode(B_OP_OVER);
    view->DrawString(Text(),BPoint(rect.left+100,rect.top+36));
    view->PopState();
  }
};

// A single outstanding decode per view. The worker never touches a list item.
class PanelFilmImages {
  struct Job {
    int32 index;
    MusicSource source;
    std::atomic<bool> cancelled{false}, done{false};
    std::unique_ptr<BBitmap> image;
    bool Matches() const {
      struct stat st{};
      return !lstat(source.path.c_str(),&st) && S_ISREG(st.st_mode)
          && MusicFileStamp(st)==source.stamp;
    }
  };
  class Reader final : public ReadWorker {
    std::shared_ptr<Job> job;
  public:
    explicit Reader(std::shared_ptr<Job> j) : ReadWorker("film preview"), job(std::move(j)) {}
    void MessageReceived(BMessage* m) override {
      if (m->what!='pfim') return ReadWorker::MessageReceived(m);
      TransferControl c;
      c.proceed=[this]{return !job->cancelled.load();};
      try {
        if (job->Matches()) {
          auto bitmap=MediaFilm::Thumbnail(job->source.path,c);
          if (job->Matches()) job->image=std::move(bitmap);
        }
      } catch (const std::exception&) {}
      job->done.store(true);
    }
  };
  ReadWorker* worker=nullptr;
  std::shared_ptr<Job> job;
  std::deque<int32> cached;
public:
  ~PanelFilmImages() { Reset(); }
  void Reset() {
    if (job) job->cancelled.store(true);
    RetireReadWorker(worker);
    job.reset();
    cached.clear();
  }
  void Pulse(BListView& list, const std::vector<AlbumRow>& rows) {
    if (job && job->done.load()) {
      int32 i=job->index;
      auto* item=dynamic_cast<FilmTrack*>(list.ItemAt(i));
      if (item && size_t(i)<rows.size() && SameAlbumRow(rows[i],job->source)) {
        item->image=std::move(job->image);
        if (item->image) cached.push_back(i);
        list.InvalidateItem(i);
      }
      RetireReadWorker(worker);
      job.reset();
    }
    if (job || list.IsHidden()) return;
    const auto bounds=list.Bounds();
    int32 first=std::max(int32(0),list.IndexOf(bounds.LeftTop()));
    for (int32 i=first; i<list.CountItems() && size_t(i)<rows.size(); ++i) {
      if (list.ItemFrame(i).top>bounds.bottom) break;
      auto* item=dynamic_cast<FilmTrack*>(list.ItemAt(i));
      if (!item || item->attempted) continue;
      if (cached.size()>=64) {
        auto old=std::find_if(cached.begin(),cached.end(),[&](int32 n){
          return !bounds.Intersects(list.ItemFrame(n));
        });
        if (old==cached.end()) return;
        if (auto* previous=dynamic_cast<FilmTrack*>(list.ItemAt(*old))) {
          previous->image.reset();
          previous->attempted=false;
        }
        cached.erase(old);
      }
      job=std::make_shared<Job>();
      job->source={rows[i].part.path,rows[i].part.stamp};
      job->index=i;
      worker=new Reader(job);
      if (!StartReadWorker(worker) || worker->PostMessage('pfim')!=B_OK) {
        RetireReadWorker(worker);
        job.reset();
      }
      item->attempted=true;
      return;
    }
  }
};
}
