// SPDX-License-Identifier: MIT
#pragma once
#include "AlbumRows.h"
#include <memory>

namespace Listi {
// Owned by one panel looper. Workers return an immutable projection, never a view.
class AlbumPanelState {
public:
  AlbumPanelState() = default;
  AlbumPanelState(const AlbumPanelState&) = delete;
  AlbumPanelState& operator=(const AlbumPanelState&) = delete;
  struct Request {};
  using Ticket = std::shared_ptr<const Request>;
  using Rows = std::vector<AlbumRow>;

  Ticket Begin() {
    Clear();
    current = std::make_shared<Request>();
    return current;
  }
  void Clear() {
    current.reset();
    rows.reset();
  }
  bool Receive(const Ticket& ticket, Rows result) {
    if (!ticket || ticket != current || rows) return false;
    rows.emplace(std::move(result));
    return true;
  }
  const Rows* Visible() const { return rows ? &*rows : nullptr; }
  std::optional<FolderPlaylist> Play(const Ticket& ticket, size_t index,
                                     const MusicSource& selected) const {
    if (!rows || ticket != current) return {};
    return AlbumQueue(*rows, index, selected);
  }
  std::optional<size_t> Active(const SpokenPart& playing) const {
    if (!rows) return {};
    return ActiveAlbumRow(*rows, playing);
  }
private:
  Ticket current;
  std::optional<Rows> rows;
};
}
