// SPDX-License-Identifier: MIT
#pragma once
#include "MediaFolderKind.h"
#include "NameFilter.h"
#include <cstdint>
#include <memory>
#include <vector>

namespace Listi {
// A session-local source ID is an explicit registration, not a device number.
// Results are display metadata only: no paths, handles, mounts or playback rights.
class MediaIndex {
public:
  using Kind = MediaFolderKind;
  struct Item {
    std::string artist, album, title;
    int disc = 0, number = 0;
    int64_t durationMs = 0;
    size_t ordinal = 0;
  };
  struct Scan {};
  using Ticket = std::shared_ptr<const Scan>;
  MediaIndex() = default;
  MediaIndex(const MediaIndex&) = delete;
  MediaIndex& operator=(const MediaIndex&) = delete;

  static Kind Tab(Kind kind) {
    switch (kind) {
      case Kind::Movies: case Kind::Series: case Kind::Video: return Kind::Video;
      case Kind::Music: case Kind::Audiobook: case Kind::Podcast: return kind;
      default: return Kind::None;
    }
  }

  bool Register(unsigned id, Kind kind) {
    const auto tab = Tab(kind);
    return id && tab != Kind::None && sources.try_emplace(id, tab).second;
  }
  bool Forget(unsigned id) {
    if (!sources.erase(id)) return false;
    for (auto& selection : selected)
      if (selection.second == id) selection.second = 0;
    return true;
  }
  bool Select(Kind kind, unsigned id) {
    const auto tab = Tab(kind);
    auto it = sources.find(id);
    if (tab == Kind::None || (id && (it == sources.end() || it->second.tab != tab))) return false;
    selected[tab] = id;
    return true;
  }
  unsigned Selection(Kind kind) const {
    auto it = selected.find(Tab(kind));
    return it == selected.end() ? 0 : it->second;
  }
  Ticket Begin(unsigned id) {
    auto it = sources.find(id);
    if (it == sources.end()) return {};
    return it->second.pending = std::make_shared<Scan>();
  }
  void Disconnect(unsigned id) {
    auto it = sources.find(id);
    if (it == sources.end()) return;
    it->second.pending.reset();
    it->second.available = false;
  }
  bool Publish(unsigned id, const Ticket& ticket, std::vector<Item> items) {
    auto it = sources.find(id);
    if (!ticket || it == sources.end() || ticket != it->second.pending) return false;
    it->second.items.swap(items);
    it->second.pending.reset();
    it->second.available = true;
    return true;
  }
  template<class Visit>
  void Search(Kind kind, const std::string& query, Visit visit) const {
    const auto key = FoldName(query);
    const auto filter = Selection(kind);
    for (const auto& [id, source] : sources) {
      if (source.tab != Tab(kind) || (filter && filter != id)) continue;
      for (const auto& item : source.items)
        if (key.empty() || FoldName(item.title).find(key) != std::string::npos ||
            FoldName(item.artist).find(key) != std::string::npos ||
            FoldName(item.album).find(key) != std::string::npos)
          visit(id, source.available, item);
    }
  }
private:
  struct Source {
    explicit Source(Kind kind) : tab(kind) {}
    Kind tab;
    Ticket pending;
    std::vector<Item> items;
    bool available = false;
  };
  std::map<unsigned, Source> sources;
  std::map<Kind, unsigned> selected;
};
}
