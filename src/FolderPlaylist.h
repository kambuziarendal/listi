// SPDX-License-Identifier: MIT
#pragma once
#include "SpokenLibrary.h"
#include <atomic>
#include <future>
#include <memory>

struct PaneEntry;
namespace Listi {
class ReadWorker;

struct FolderPlaylist {
  std::vector<SpokenPart> tracks;
  size_t index = 0;
};

// Explicit Play captures the visible rows under the window lock. A disposable
// reader checks their identities and contents without borrowing any pane rows.
class FolderPlaylistScan {
public:
  FolderPlaylistScan(const std::string& folder, const std::vector<PaneEntry*>& rows,
                     const std::string& selected);
  ~FolderPlaylistScan();
  bool Ready() const;
  FolderPlaylist Take() { return result.get(); }
private:
  std::shared_ptr<std::atomic_bool> cancelled = std::make_shared<std::atomic_bool>(false);
  ReadWorker* reader = nullptr;
  std::future<FolderPlaylist> result;
};
}
