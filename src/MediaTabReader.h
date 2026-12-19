// SPDX-License-Identifier: MIT
#pragma once
#include "AlbumArtwork.h"
#include "AlbumSummary.h"
#include "MediaTabs.h"
#include "ReadWorker.h"
#include "VirtualFile.h"
#include <Bitmap.h>
#include <Messenger.h>
#include <fs_info.h>

namespace Listi {
struct MediaTabResult {
  MediaTabs::Ticket ticket;
  std::vector<AlbumRow> rows;
  AlbumSummary info;
  std::string error;
  std::atomic<bool> complete{false}, artworkReady{false}, cancelled{false};
  std::shared_ptr<const BBitmap> artwork;
};

class MediaTabReader final : public ReadWorker {
public:
  static constexpr uint32 load = 'apld', ready = 'aprd';
  using Identity = std::pair<int64_t,int64_t>;
  MediaTabReader(BHandler* target, std::shared_ptr<MediaTabResult> out, std::string path,
                 Identity expected, MediaFolderKind mode)
      : ReadWorker("media tab reader"), result(std::move(out)), owner(target),
        folder(std::move(path)), root(expected), kind(mode) {}

  void MessageReceived(BMessage* m) override {
    if (m->what != load) return BLooper::MessageReceived(m);
    Album album;
    TransferControl control{};
    control.proceed = [this] { return !result->cancelled.load(); };
    try {
      control.Check();
      CheckRoot();
      if (kind == MediaFolderKind::Music) {
        album = ReadPanelAlbum(folder, control);
        result->info = SummarizeAlbum(album, folder);
        control.Check();
        result->rows = AlbumRows(album, {}, {}, {}, AlbumOrder::Original, false);
      } else if (kind == MediaFolderKind::Video) {
        result->rows = Videos(control);
      } else {
        auto library = ReadSpokenLibrary(folder, kind == MediaFolderKind::Podcast, result->cancelled);
        control.Check();
        result->rows = SpokenFileRows(library);
      }
      control.Check();
      CheckRoot();
    } catch (const std::exception& e) {
      result->error = e.what();
    }
    if (result->cancelled.load()) return;
    result->complete.store(true);
    BMessage done(ready);
    owner.SendMessage(&done, (BHandler*)nullptr, 0);
    if (kind == MediaFolderKind::Music && result->error.empty() && !result->cancelled.load()) {
      try {
        CoverStatus status{};
        result->artwork = DecodeAlbumCover(album, control, status);
      } catch (const std::exception&) {
        // Local artwork is optional. Never invalidate an already usable list.
      }
    }
    result->artworkReady.store(true);
    owner.SendMessage(&done, (BHandler*)nullptr, 0);
  }
private:
  std::shared_ptr<MediaTabResult> result;
  BMessenger owner;
  std::string folder;
  Identity root;
  MediaFolderKind kind;

  void CheckRoot() const {
    struct stat st{};
    fs_info volume{};
    if (root.first < 0 || root.second < 0 || lstat(folder.c_str(), &st) || !S_ISDIR(st.st_mode)
        || st.st_dev != root.first || st.st_ino != root.second
        || fs_stat_dev(st.st_dev, &volume) != B_OK || (volume.flags & B_FS_IS_SHARED))
      throw std::runtime_error("Reopen the original local folder.");
  }
  std::vector<AlbumRow> Videos(const TransferControl& control) {
    std::vector<AlbumRow> rows;
    for (const auto& file : ListFiles(folder, control)) {
      control.Check();
      struct stat st{};
      if (file.link || lstat(file.path.c_str(), &st) || st.st_dev != root.first) continue;
      if (S_ISDIR(st.st_mode)) {
        rows.push_back({{file.path, MusicFileStamp(st), file.name, {}}, {}, {}, 0, true, true});
        continue;
      }
      if (!S_ISREG(st.st_mode)) continue;
      try {
        const bool video = ClassifyLocalMediaFile(file.path, st) == LocalMediaKind::Video;
        rows.push_back({{file.path, MusicFileStamp(st), file.name, {}}, {}, {}, 0, !video});
      } catch (const std::runtime_error&) {
        // A changed or unreadable candidate cannot become playable.
      }
    }
    SortAlbumRows(rows, AlbumOrder::Title, false);
    return rows;
  }
};
}
