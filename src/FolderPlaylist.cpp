// SPDX-License-Identifier: MIT
#include "FolderPlaylist.h"
#include "MediaFolderKind.h"
#include "MusicRecognitionStore.h"
#include "PaneModel.h"
#include "PlaybackPolicy.h"
#include "ReadWorker.h"
#include "UnavailableVolume.h"
#include <chrono>
#include <filesystem>
#include <fs_info.h>

namespace Listi {
namespace {
constexpr uint32 kReadTracks = 'fmrd';
struct Candidate {
  std::string path, name;
  int64_t device, node;
};

class PlaylistReader : public ReadWorker {
public:
  PlaylistReader(std::vector<Candidate> entries, std::string selectedPath,
                 std::shared_ptr<std::atomic_bool> stop, std::promise<FolderPlaylist> reply)
      : ReadWorker("Folder playlist reader"), files(std::move(entries)), selected(std::move(selectedPath)),
        cancelled(std::move(stop)), result(std::move(reply)) {}

  void MessageReceived(BMessage* message) override {
    if (message->what != kReadTracks) {
      ReadWorker::MessageReceived(message);
      return;
    }
    try {
      FolderPlaylist playlist;
      for (const auto& file : files) {
        CheckActive();
        fs_info volume{};
        if (InterruptedVolumes().ContainsDevice(file.device) || InterruptedVolumes().Contains(file.path) ||
            fs_stat_dev(file.device, &volume) != 0 || (volume.flags & B_FS_IS_SHARED))
          continue;
        struct stat st{};
        if (lstat(file.path.c_str(), &st) || !S_ISREG(st.st_mode) ||
            st.st_dev != file.device || st.st_ino != file.node) continue;
        try {
          const auto kind = ClassifyLocalMediaFile(file.path, st);
          if (kind != LocalMediaKind::Audio && kind != LocalMediaKind::Video) continue;
        } catch (const std::runtime_error&) {
          continue; // Missing, unreadable or replaced since the row was displayed.
        }
        if (file.path == selected) playlist.index = playlist.tracks.size();
        playlist.tracks.push_back({file.path, MusicFileStamp(st), file.name, ""});
      }
      CheckActive();
      result.set_value(std::move(playlist));
    } catch (...) {
      result.set_exception(std::current_exception());
    }
  }
private:
  std::vector<Candidate> files;
  std::string selected;
  std::shared_ptr<std::atomic_bool> cancelled;
  std::promise<FolderPlaylist> result;
  void CheckActive() const {
    if (cancelled->load() || !embeddedPlaybackEnabled) throw Cancelled();
  }
};
}

FolderPlaylistScan::FolderPlaylistScan(const std::string& folder, const std::vector<PaneEntry*>& rows,
                                       const std::string& selected) {
  auto parent = std::filesystem::path(folder).lexically_normal();
  if (!parent.has_filename() && parent != parent.root_path()) parent = parent.parent_path();
  std::vector<Candidate> files;
  if (parent.is_absolute()) {
    for (const auto* row : rows) {
      if (row && !row->parent && !row->directory && !row->unmountedDisk && row->kind == 0 &&
          row->sizeKnown && row->device >= 0 && row->node >= 0 &&
          std::filesystem::path(row->path).parent_path() == parent)
        files.push_back({row->path, row->name, row->device, row->node});
    }
  }
  std::promise<FolderPlaylist> reply;
  result = reply.get_future();
  reader = new PlaylistReader(std::move(files), selected, cancelled, std::move(reply));
  if (!StartReadWorker(reader) || reader->PostMessage(kReadTracks) != B_OK) {
    RetireReadWorker(reader);
    throw std::runtime_error("Cannot start folder playlist reader");
  }
}

FolderPlaylistScan::~FolderPlaylistScan() {
  cancelled->store(true);
  RetireReadWorker(reader);
}

bool FolderPlaylistScan::Ready() const {
  return result.wait_for(std::chrono::seconds(0)) == std::future_status::ready;
}
}
