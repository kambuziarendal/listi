// SPDX-License-Identifier: MIT
#pragma once
#include "AlbumRows.h"
#include "MediaArchive.h"
#include <array>
#include <set>
#include <optional>

namespace Listi {
// One open folder per tab. No path or device is a persistent identity.
class MediaTabs {
public:
  using Kind = MediaFolderKind;
  using Ticket = MediaIndex::Ticket;
  inline static constexpr std::array<Kind,4> kinds{
      Kind::Music, Kind::Audiobook, Kind::Podcast, Kind::Video};
  struct View {
    std::string query;
    AlbumOrder order = AlbumOrder::Original;
    MusicSource selection;
    std::optional<std::string> artist, album;
    size_t spokenGroup = 0;
    void SelectArtist(std::optional<std::string> value) {
      if (artist==value) return;
      artist=std::move(value);
      album.reset();
    }
    bool Matches(const MediaIndex::Item& item) const {
      return (!artist || *artist==item.artist) && (!album || *album==item.album);
    }
  };
  MediaTabs() {
    for (unsigned i=0; i<kinds.size(); ++i) {
      index.Register(i+1, kinds[i]);
      index.Select(kinds[i], i+1);
    }
  }
  static bool Stacked(float width, float required) { return width < required; }
  unsigned Current() const { return current; }
  Kind Type() const { return kinds[current]; }
  bool Library() const { return library; }
  bool Saved() const { return saved.has_value(); }
  bool SetSaved(std::vector<MediaSnapshot> lists) {
    if (!Loaded() || !library || Saved()) return false;
    for (const auto& list:lists) if (list.kind!=Type()) return false;
    history[current].artist.reset();
    history[current].album.reset();
    saved=std::move(lists);
    return true;
  }
  void BackToFolder() { saved.reset(); }
  MediaSnapshot Snapshot(std::string folder) const {
    MediaSnapshot result{std::move(folder),Type(),{}};
    if (Loaded() && library && !Saved() && Online())
      index.Search(Type(),"",[&](unsigned,bool,const auto& item){ result.items.push_back(item); });
    return result;
  }
  View& Settings() { return Saved() ? history[current] : library ? browse[current] : views[current]; }
  bool ToggleLibrary() {
    if (!Loaded()) return false;
    saved.reset();
    library = !library;
    return true;
  }
  bool Loaded() const { return !closed && rows[current].has_value(); }
  bool Online() const { return !closed && !offline; }
  bool CanPlay() const { return !library && Online() && Loaded(); }
  bool Switch(unsigned next) {
    if (closed || next >= kinds.size() || current == next) return false;
    if (!Loaded()) index.Disconnect(current+1);
    saved.reset();
    library = false;
    current = next;
    return true;
  }
  bool ResetFolder() {
    if (!Online() || library) return false;
    index.Disconnect(current+1);
    rows[current].reset();
    browse[current]=View{};
    views[current]=View{};
    return true;
  }
  Ticket Begin() {
    return Online() && !Loaded() ? index.Begin(current+1) : Ticket{};
  }
  bool Publish(const Ticket& ticket, std::vector<AlbumRow> value) {
    if (!Online() || Loaded() || !ticket) return false;
    std::vector<MediaIndex::Item> items;
    items.reserve(value.size());
    for (size_t i=0; i<value.size(); ++i) {
      const auto& r=value[i];
      if (Type()==Kind::Video && r.fileOnly) continue;
      items.push_back({r.artist, r.album, r.part.title, r.part.disc, r.part.track,
                       r.durationMs, items.size()});
    }
    if (!index.Publish(current+1, ticket, std::move(items))) return false;
    rows[current] = std::move(value);
    return true;
  }
  // Enumerate unfiltered keys so a failed search never hides the way back.
  bool Spoken() const {
    return !library && (Type()==Kind::Audiobook || Type()==Kind::Podcast);
  }
  struct GroupChoice {
    size_t id;
    std::string title, creator;
    size_t count;
  };
  std::vector<GroupChoice> SpokenGroups() const {
    std::vector<GroupChoice> groups;
    if (!Loaded() || !Spoken()) return groups;
    for (const auto& row:*rows[current]) {
      if (!row.spokenGroup) continue;
      if (groups.empty() || groups.back().id!=row.spokenGroup)
        groups.push_back({row.spokenGroup,row.album,row.artist,0});
      ++groups.back().count;
    }
    return groups;
  }
  struct MusicChoices { std::vector<std::string> artists, albums; };
  MusicChoices Choices() const {
    if (Type()!=Kind::Music || !Loaded()) return {};
    const auto& artist=SelectedView().artist;
    std::set<std::string> artists,albums;
    auto add=[&](const MediaIndex::Item& item) {
      artists.insert(item.artist);
      if (!artist || *artist==item.artist) albums.insert(item.album);
    };
    if (saved) {
      for (const auto& list:*saved)
        for (const auto& item:list.items) add(item);
    } else {
      index.Search(Type(),"",[&](unsigned id,bool,const auto& item) {
        if (id==current+1) add(item);
      });
    }
    return {{artists.begin(),artists.end()},{albums.begin(),albums.end()}};
  }
  std::vector<AlbumRow> Visible(bool showAll=false) const {
    std::vector<AlbumRow> out;
    if (!Loaded()) return out;
    const auto& settings=SelectedView();
    if (saved) {
      const auto key=FoldName(settings.query);
      unsigned n=0;
      for (const auto& list:*saved) {
        const auto label=std::to_string(++n)+" · "+list.folder;
        for (const auto& item:list.items) {
          if (!settings.Matches(item)) continue;
          if (!key.empty() && FoldName(label).find(key)==std::string::npos &&
              FoldName(item.title).find(key)==std::string::npos &&
              FoldName(item.artist).find(key)==std::string::npos &&
              FoldName(item.album).find(key)==std::string::npos) continue;
          out.push_back({{{},{},item.title,label,item.disc,item.number},
                         item.artist,item.album,item.durationMs,true});
        }
      }
    } else if (!library && Type()==Kind::Video) {
      // Sidecars and directories are local navigation, not library entries.
      const auto key=FoldName(settings.query);
      for (const auto& row:*rows[current]) {
        if (!row.directory && (row.fileOnly && !showAll)) continue;
        if (!row.directory && !key.empty() && FoldName(row.part.title).find(key)==std::string::npos) continue;
        out.push_back(row);
      }
    } else index.Search(Type(), settings.query, [&](unsigned source, bool, const auto& item) {
      if (source != current+1 || !settings.Matches(item)) return;
      if (!library) {
        const auto& row=rows[current]->at(item.ordinal);
        if (Spoken() && settings.spokenGroup && settings.spokenGroup!=row.spokenGroup) return;
        out.push_back(row);
      }
      else out.push_back({{{}, {}, item.title, {}, item.disc, item.number},
                          item.artist, item.album, item.durationMs, true});
    });
    if (library && settings.order == AlbumOrder::Original)
      std::stable_sort(out.begin(),out.end(),[](const AlbumRow& a,const AlbumRow& b) {
        return std::tie(a.artist,a.album,a.part.disc,a.part.track) <
               std::tie(b.artist,b.album,b.part.disc,b.part.track);
      });
    else SortAlbumRows(out, settings.order, false);
    if (!library && Type()==Kind::Video)
      std::stable_partition(out.begin(),out.end(),[](const auto& row){return row.directory;});
    return out;
  }
  void Disconnect() {
    offline = true;
    for (unsigned i=1; i<=kinds.size(); ++i) index.Disconnect(i);
  }
  void Close() {
    Disconnect();
    saved.reset();
    closed = true;
    for (auto& list : rows) list.reset();
  }
private:
  const View& SelectedView() const {
    return Saved() ? history[current] : library ? browse[current] : views[current];
  }
  MediaIndex index;
  std::array<View,4> views, browse, history;
  std::optional<std::vector<MediaSnapshot>> saved;
  bool library = false;
  std::array<std::optional<std::vector<AlbumRow>>,4> rows;
  unsigned current = 0;
  bool offline = false, closed = false;
};

// Folder playback starts at the file boundary. Never queue a chapter as a
// whole file more than once; bookmarks and chapter navigation stay in SpokenWindow.
inline std::vector<AlbumRow> SpokenFileRows(const SpokenLibrary& library) {
  std::vector<AlbumRow> rows;
  std::set<std::string> seen;
  size_t id=0;
  for (const auto& group : library.groups) {
    ++id;
    for (const auto& part : group.parts) {
      if (part.startMs || !seen.insert(part.path).second) continue;
      auto file = part;
      file.endMs = 0;
      if (file.title.empty()) file.title = file.path.substr(file.path.rfind('/')+1);
      rows.push_back({std::move(file),group.creator,group.title,0,false,false,id});
    }
  }
  return rows;
}
}
