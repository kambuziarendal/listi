// SPDX-License-Identifier: MIT
#pragma once
#include "AlbumArtwork.h"
#include "MediaTabs.h"
#include "MusicFacetList.h"
#include "ReadWorker.h"
#include "VirtualFile.h"
#include <Bitmap.h>
#include <LayoutBuilder.h>
#include <ScrollView.h>
#include <StringView.h>

namespace Listi {
// The selected row owns the request. Changing view drops the entire job,
// including a result posted too late, without handing a view to the reader.
class SpokenPanel final : public BGroupView {
  struct Job {
    MusicSource source;
    std::atomic<bool> cancel{false}, ready{false};
    std::unique_ptr<BBitmap> bitmap;
  };
  class Reader final : public ReadWorker {
    std::shared_ptr<Job> job;
  public:
    explicit Reader(std::shared_ptr<Job> work) : ReadWorker("spoken artwork"), job(std::move(work)) {}
    void MessageReceived(BMessage* m) override {
      if (m->what!='spcv') return ReadWorker::MessageReceived(m);
      TransferControl c;
      c.proceed=[this]{ return !job->cancel.load(); };
      try { job->bitmap=ReadSpokenCover(job->source.path,job->source.stamp,c); }
      catch (const std::exception&) {} // Artwork never gates playback.
      job->ready.store(true);
    }
  };
  MusicFacetList* groups;
  CoverView* cover;
  ReadWorker* reader=nullptr;
  std::shared_ptr<Job> job;
  bool podcasts;
public:
  SpokenPanel(bool podcast, const char* label)
      : BGroupView(podcast?"podcast view":"audiobook view",B_HORIZONTAL,6),
        groups(new MusicFacetList(podcast?"podcast series":"audiobook titles")),
        cover(new CoverView(podcast?"podcast cover":"audiobook cover",76)), podcasts(podcast) {
    cover->Hide();
    cover->SetToolTip(label);
    auto* scroll=new BScrollView("spoken groups",groups,0,true,true);
    scroll->SetExplicitMinSize(BSize(68,54));
    scroll->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED,100));
    auto* header=new BStringView("spoken heading",label);
    header->SetTruncation(B_TRUNCATE_END);
    BLayoutBuilder::Group<>(this).Add(cover,0)
        .AddGroup(B_VERTICAL,2).Add(header,0).Add(scroll).End();
    Hide();
  }
  ~SpokenPanel() override { Cancel(); }
  void Populate(const MediaTabs& tabs, size_t selected, const char* all,
                std::function<void(size_t)> choose) {
    std::vector<std::string> keys,labels;
    for (const auto& group:tabs.SpokenGroups()) {
      keys.push_back(std::to_string(group.id));
      std::string label=group.title;
      if (!podcasts && !group.creator.empty()) label+="  ·  "+group.creator;
      labels.push_back(label+"  ("+std::to_string(group.count)+")");
    }
    groups->Populate(keys,selected ? std::optional<std::string>(std::to_string(selected)) : std::nullopt,
                     all,"—",&labels);
    groups->changed=[choose](const auto& key){ choose(key ? std::stoull(*key) : 0); };
    if (IsHidden(this)) Show();
  }
  void Cancel() {
    if (job) job->cancel.store(true);
    RetireReadWorker(reader);
    cover->SetCover(nullptr);
    if (!cover->IsHidden(cover)) cover->Hide();
    job.reset();
  }
  void Deactivate() {
    groups->changed={};
    Cancel();
    if (!IsHidden(this)) Hide();
  }
  void Request(const MusicSource& source) {
    if (job && job->source.path==source.path && job->source.stamp==source.stamp) return;
    Cancel();
    if (source.path.empty() || source.stamp.empty()) return;
    job=std::make_shared<Job>();
    job->source=source;
    reader=new Reader(job);
    if (!StartReadWorker(reader) || reader->PostMessage('spcv')!=B_OK) Cancel();
  }
  void Finish() {
    if (!reader || !job || !job->ready.load()) return;
    RetireReadWorker(reader);
    if (job->bitmap) {
      cover->SetCover(job->bitmap.get());
      cover->Show();
    }
  }
};
}
