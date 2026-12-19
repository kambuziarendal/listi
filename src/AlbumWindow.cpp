// SPDX-License-Identifier: MIT
#include "AlbumWindow.h"
#include "PluginLoader.h"
#include "Album.h"
#include "AlbumArtwork.h"
#include "AdaptiveScrollView.h"
#include "Common.h"
#include "MusicRecognitionWindow.h"
#include "ThemeTextView.h"
#include "DisplayPathBytes.h"
#include "ExclusiveFileOutput.h"
#include "InspectorContent.h"
#include "VirtualFile.h"

#include <Application.h>
#include <Bitmap.h>
#include <Button.h>
#include <FilePanel.h>
#include <LayoutBuilder.h>
#include <ListView.h>
#include <Path.h>
#include <ScrollView.h>
#include <StringItem.h>
#include <StringView.h>
#include <View.h>
#include <Window.h>
#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <limits>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <utility>
#include <Catalog.h>

#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "AlbumWindow"


namespace Listi {
namespace {
constexpr uint32 kLoad = 'ablo', kLoaded = 'abld', kSelection = 'absl',
                 kExport = 'abex', kSave = 'absv', kChooseEdition = 'abce',
                 kCompare = 'abcm', kEditionCover = 'abec', kCompared = 'abcp';

std::string Text(const std::string &value, const char *fallback) {
  return value.empty() ? fallback : DisplayPathBytes(value);
}

std::string Time(int64_t durationMs) {
  const auto seconds = durationMs / 1000;
  const auto minutes = seconds / 60;
  return std::to_string(minutes) + ":" + (seconds % 60 < 10 ? "0" : "") +
         std::to_string(seconds % 60);
}

std::string AlbumHeading(const std::vector<AlbumTrack> &tracks, size_t begin,
                         size_t end) {
  const auto &first = tracks[begin].tags;
  if (first.album.empty() && std::any_of(tracks.begin() + begin, tracks.begin() + end,
                                        [](const auto &track) { return track.flacReadError; }))
    return B_TRANSLATE("Could not read FLAC metadata");
  const std::string *performer = nullptr;
  bool variousArtists = false, variousYears = false;
  bool missingTime = false, timeOverflow = false;
  int64_t durationMs = 0;
  for (size_t i = begin; i < end; ++i) {
    const auto &tags = tracks[i].tags;
    if (!tags.artist.empty()) {
      if (!performer) performer = &tags.artist;
      else if (*performer != tags.artist) variousArtists = true;
    }
    variousYears |= first.year != tags.year;
    missingTime |= tags.durationMs <= 0;
    if (tags.durationMs > 0) {
      if (tags.durationMs > std::numeric_limits<int64_t>::max() - durationMs)
        timeOverflow = true;
      else
        durationMs += tags.durationMs;
    }
  }
  const std::string year = first.year > 0 ? std::to_string(first.year) : "Unknown year";
  std::string duration = "Unknown duration";
  if (timeOverflow)
    duration = "Total duration out of range";
  else if (durationMs > 0)
    duration = Time(durationMs) + (missingTime ? " known time" : " total");
  std::string performers = "Track artist: unknown";
  if (variousArtists) performers = "Various track artists";
  else if (performer) performers = "Track artist: " + DisplayPathBytes(*performer);
  return Text(first.album, "Unknown album") + "  /  " + performers + "  /  " +
         (variousYears ? "Year varies" : year) + "  /  " + duration;
}

std::string TrackLabel(const AlbumTrack &track) {
  const auto &tags = track.tags;
  const auto &path = track.source.path;
  const std::string name = path.substr(path.find_last_of('/') + 1);
  const std::string number = tags.track > 0 ? std::to_string(tags.track) : "?";
  const std::string time = tags.durationMs > 0 ? Time(tags.durationMs) : "Unknown time";
  const std::string year = tags.year > 0 ? std::to_string(tags.year) : "Unknown year";
  const std::string title = DisplayPathBytes(tags.title.empty() ? name : tags.title);
  if (track.flacReadError) {
    std::string label = "      " + number + ". " + title;
    if (!tags.artist.empty()) label += "  /  " + DisplayPathBytes(tags.artist);
    if (tags.year > 0) label += "  /  " + year;
    if (tags.durationMs > 0) label += "  /  " + time;
    return label + "  /  " + B_TRANSLATE("Could not read FLAC metadata");
  }
  return "      " + number + ". " + title + "  /  " +
         Text(tags.artist, "Unknown artist") + "  /  " + year + "  /  " +
         track.format + "  /  " + time;
}

struct LoadedAlbum {
  std::mutex lock;
  Album album;
  CoverStatus artwork = CoverStatus::Missing;
  std::unique_ptr<BBitmap> cover;
  std::string error;
};

struct EditionJob {
  std::atomic<bool> cancel{false};
  std::mutex lock;
  std::vector<AlbumTrack> verified;
  std::string comparison, coverStatus, error;
  std::unique_ptr<BBitmap> cover;
  bool requestedCover = false;
  bool embeddedCoverCandidate = false;
  std::vector<uint8_t> coverBytes;
};

bool SameEditionInputs(const std::vector<AlbumTrack> &left, const std::vector<AlbumTrack> &right) {
  if (left.size() != right.size()) return false;
  for (size_t i = 0; i < left.size(); ++i) {
    const auto &a = left[i], &b = right[i];
    if (a.source.path != b.source.path || a.source.stamp != b.source.stamp ||
        a.edition.releaseId != b.edition.releaseId || a.edition.trackId != b.edition.trackId ||
        a.edition.disc != b.edition.disc || a.edition.position != b.edition.position)
      return false;
  }
  return true;
}

// Headings are excluded from selection, but they are content, not disabled commands.
class HeadingItem : public BStringItem {
public:
  explicit HeadingItem(const char *text) : BStringItem(text) { SetEnabled(false); }
  void DrawItem(BView *owner, BRect frame, bool complete) override {
    owner->PushState();
    owner->SetHighColor(ui_color(B_LIST_ITEM_TEXT_COLOR));
    BStringItem::DrawItem(owner, frame, complete);
    owner->PopState();
  }
};

class TrackItem : public BStringItem {
public:
  const size_t index;
  TrackItem(const AlbumTrack &track, size_t i)
      : BStringItem(TrackLabel(track).c_str()), index(i) {}
};

class AlbumWindow : public BWindow {
  const std::string folder;
  std::shared_ptr<LoadedAlbum> loaded;
  bool reloadRequested = false;
  int64 lookupSerial = 0;
  std::shared_ptr<EditionJob> job;
  std::string releaseId, localCoverStatus;
  std::unique_ptr<BBitmap> localArt, editionArt;
  BButton *choose, *compare, *lookupCover;
  BStringView *editionStatus;
  ThemeTextView *editionResult;
  BScrollView *editionScroll;
  std::vector<AlbumTrack> tracks;
  CoverView *cover;
  BStringView *coverStatus;
  BListView *rows;
  BStringView *status;
  BButton *exportButton;
  std::unique_ptr<BFilePanel> picker;
  int64 pickerSerial = 0;
  std::vector<AlbumTrack> pending;

  void Status(const std::string &text) {
    status->SetText(text.c_str());
    status->SetToolTip(text.c_str());
  }

  void SetCover(const BBitmap *bitmap, const std::string &description) {
    cover->SetCover(bitmap);
    coverStatus->SetText(description.c_str());
    cover->SetToolTip(description.c_str());
    if (bitmap && cover->IsHidden(cover)) cover->Show();
    if (!bitmap && !cover->IsHidden(cover)) cover->Hide();
  }

  void SetReport(const std::string &report) {
    editionResult->SetText(report.c_str());
    editionResult->ScrollToOffset(0);
    if (!report.empty() && editionScroll->IsHidden(editionScroll)) editionScroll->Show();
    if (report.empty() && !editionScroll->IsHidden(editionScroll)) editionScroll->Hide();
  }

  void Load() {
    // Recognition posts one change per containing directory. Permit one active
    // local scan and one follow-up, even for an album spread across many discs.
    if (loaded) {
      reloadRequested = true;
      return;
    }
    if (job) job->cancel = true;
    job.reset();
    releaseId.clear();
    choose->SetEnabled(false);
    compare->SetEnabled(false);
    lookupCover->SetEnabled(false);
    editionStatus->SetText(B_TRANSLATE("Reading accepted edition…"));
    SetReport("");
    SetCover(nullptr, "");
    localArt.reset();
    editionArt.reset();
    while (rows->CountItems()) delete rows->RemoveItem(rows->CountItems() - 1);
    tracks.clear();
    exportButton->SetEnabled(false);
    Status("Reading local album…");
    try {
      loaded = std::make_shared<LoadedAlbum>();
      std::thread([result = loaded, source = folder, target = BMessenger(this)] {
        {
          std::lock_guard<std::mutex> guard(result->lock);
          try {
            result->album = ReadAlbum(source);
            result->cover = DecodeAlbumCover(result->album, {}, result->artwork);
          } catch (const std::exception &error) {
            result->error = error.what();
          }
        }
        target.SendMessage(kLoaded);
      }).detach();
    } catch (const std::exception &error) {
      loaded.reset();
      editionStatus->SetText("");
      Status(std::string("Could not read album: ") + error.what());
    }
  }

  void AddHeading(const std::string &text) {
    auto item = std::make_unique<HeadingItem>(text.c_str());
    if (rows->AddItem(item.get()))
      item.release();
  }

  void Render() {
    auto result = std::move(loaded);
    if (!result)
      return;
    if (reloadRequested) {
      reloadRequested = false;
      Load();
      return;
    }
    std::lock_guard<std::mutex> guard(result->lock);
    if (!result->error.empty()) {
      editionStatus->SetText("");
      Status("Could not read album: " + result->error);
      return;
    }
    tracks = std::move(result->album.tracks);
    if (tracks.empty()) {
      editionStatus->SetText("");
      Status("No supported local music files were found.");
      return;
    }
    localArt = std::move(result->cover);
    switch (result->artwork) {
    case CoverStatus::Found: localCoverStatus = B_TRANSLATE("Local cover: found"); break;
    case CoverStatus::Missing: localCoverStatus = B_TRANSLATE("Local cover: not found"); break;
    case CoverStatus::TooLarge: localCoverStatus = B_TRANSLATE("Local cover: too large"); break;
    case CoverStatus::Unsupported: localCoverStatus = B_TRANSLATE("Local cover: unsupported format"); break;
    case CoverStatus::Invalid: localCoverStatus = B_TRANSLATE("Local cover: could not decode"); break;
    }
    SetCover(localArt.get(), localCoverStatus);
    bool mixed;
    releaseId = AlbumReleaseId(tracks, mixed);
    const std::string edition = mixed ? "Different editions accepted for these files" :
        releaseId.empty() ? "No MusicBrainz edition accepted" : "Edition: " + releaseId;
    editionStatus->SetText(edition.c_str());
    editionStatus->SetToolTip(edition.c_str());
    choose->SetEnabled(tracks.size() <= 256 && MediaPlugin());
    compare->SetEnabled(!releaseId.empty() && MediaPlugin());
    lookupCover->SetEnabled(!releaseId.empty() && MediaPlugin());
    size_t end = 0;
    size_t discEnd = 0;
    for (size_t i = 0; i < tracks.size(); ++i) {
      const auto &track = tracks[i];
      if (i == end) {
        end = i + 1;
        while (end < tracks.size() && tracks[end].tags.album == track.tags.album)
          ++end;
        AddHeading(AlbumHeading(tracks, i, end));
        AddHeading("  " + AlbumArtistStatus(tracks, i, end));
      }
      if (i == discEnd) {
        discEnd = i + 1;
        while (discEnd < end && tracks[discEnd].tags.disc == track.tags.disc)
          ++discEnd;
        const std::string disc = track.tags.disc > 0 ? "Disc " + std::to_string(track.tags.disc) :
                                                       "Disc unknown";
        AddHeading("  " + disc + "  /  " + DiscNumberingStatus(tracks, i, discEnd));
      }
      auto row = std::make_unique<TrackItem>(track, i);
      if (rows->AddItem(row.get()))
        row.release();
    }
    Status(std::to_string(tracks.size()) + (tracks.size() == 1 ? " track." : " tracks.") +
           " Select tracks to export a playlist.");
    rows->MakeFocus();
  }

  void ChooseEdition() {
    if (!MediaPlugin()) return;
    if (tracks.empty() || !choose->IsEnabled()) return;
    std::vector<std::string> paths;
    for (const auto &track : tracks) paths.push_back(track.source.path);
    try { OpenMusicRecognitionWindow(BMessenger(this), std::move(paths)); }
    catch (const std::exception &error) { SetReport(error.what()); }
  }

  void Lookup(bool requestCover) {
    if (job || releaseId.empty() || !MediaPlugin()) return;
    SetCover(localArt.get(), localCoverStatus);
    editionArt.reset();
    SetReport(requestCover ? "Looking up this edition and its Cover Art Archive image…"
                           : "Reading this edition’s MusicBrainz track list…");
    compare->SetEnabled(false);
    lookupCover->SetEnabled(false);
    try {
      job = std::make_shared<EditionJob>();
      job->requestedCover = requestCover;
      std::thread([work = job, id = releaseId, source = folder, serial = ++lookupSerial,
                   target = BMessenger(this)] {
        {
          std::lock_guard<std::mutex> guard(work->lock);
          try {
            auto reply = LookupAlbumEdition(id, work->requestedCover, work->cancel);
            if (work->cancel) return;
            if (reply.releaseId != id) throw std::runtime_error("Unexpected release ID.");
            // Check membership, file revisions and accepted edition again after I/O.
            auto album = ReadAlbum(source);
            work->verified = std::move(album.tracks);
            work->embeddedCoverCandidate = album.embeddedCoverCandidate;
            work->comparison = CompareAlbumEdition(work->verified, reply);
            if (work->requestedCover) {
              work->cover = DecodeCover(reply.cover, {});
              work->coverStatus = !reply.cover.empty() && !work->cover ?
                  "Edition cover could not be displayed." : reply.coverStatus;
              if (work->cover) work->coverBytes = std::move(reply.cover);
            }
          } catch (const std::exception &error) { work->error = error.what(); }
        }
        if (!work->cancel) {
          BMessage finished(kCompared);
          finished.AddInt64("serial", serial);
          target.SendMessage(&finished);
        }
      }).detach();
    } catch (const std::exception &error) {
      job.reset();
      SetReport(error.what());
      compare->SetEnabled(true);
      lookupCover->SetEnabled(true);
    }
  }

  void FinishComparison() {
    auto work = std::move(job);
    if (!work) return;
    std::lock_guard<std::mutex> guard(work->lock);
    compare->SetEnabled(true);
    lookupCover->SetEnabled(true);
    if (!work->error.empty()) {
      SetReport("Edition lookup not confirmed: " + work->error);
      return;
    }
    if (!SameEditionInputs(tracks, work->verified)) {
      Load();
      return;
    }
    std::string report = work->comparison;
    if (work->requestedCover) {
      if (work->cover) {
        RememberEditionCover(folder, releaseId, tracks, work->embeddedCoverCandidate,
                             std::move(work->coverBytes));
        editionArt = std::move(work->cover);
        SetCover(editionArt.get(), "Edition cover: Cover Art Archive");
      }
      if (!work->coverStatus.empty()) report += "\n" + work->coverStatus;
    }
    SetReport(report);
  }

  void PickDestination() {
    if (!MediaPlugin()) throw std::runtime_error("Install listi_media to export playlists.");
    if (!pending.empty())
      return;
    for (int32 i = 0; i < rows->CountItems(); ++i) {
      auto *track = dynamic_cast<TrackItem *>(rows->ItemAt(i));
      if (track && track->IsSelected())
        pending.push_back(tracks[track->index]);
    }
    if (pending.empty())
      return;
    BMessenger target(this);
    BMessage save(kSave);
    save.AddInt64("album picker", ++pickerSerial);
    picker = std::make_unique<BFilePanel>(B_SAVE_PANEL, &target, nullptr, 0, false, &save);
    picker->SetPanelDirectory(folder.c_str());
    picker->SetSaveText("album.m3u8");
    exportButton->SetEnabled(false);
    Status(std::to_string(pending.size()) + " selected. Choose where to save the playlist.");
    picker->Show();
  }

  void Save(const BMessage &message) {
    auto selection = std::move(pending);
    pending.clear();
    exportButton->SetEnabled(rows->CurrentSelection() >= 0 && MediaPlugin());
    try {
      entry_ref directory;
      const char *leaf;
      if (message.FindRef("directory", &directory) != B_OK ||
          message.FindString("name", &leaf) != B_OK)
        throw std::runtime_error("The save dialog did not provide a destination.");
      BPath destination(&directory);
      if (destination.InitCheck() != B_OK || destination.Append(leaf) != B_OK)
        throw std::runtime_error("The destination folder is no longer available.");
      ExportAlbumPlaylist(selection, destination.Path());
      Status("Playlist saved.");
    } catch (const OutputNotConfirmed &error) {
      Status(std::string("Playlist save not confirmed: ") + error.what());
    } catch (const std::exception &error) {
      Status(std::string("Playlist not saved: ") + error.what());
    }
  }

public:
  explicit AlbumWindow(const std::string &path)
      : BWindow(BRect(0, 0, 840, 490), B_TRANSLATE("Listi: Album"), B_TITLED_WINDOW,
                B_AUTO_UPDATE_SIZE_LIMITS), folder(path) {
    auto *location = new BStringView("album folder", DisplayPathBytes(folder).c_str());
    location->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));
    location->SetTruncation(B_TRUNCATE_MIDDLE);
    location->SetToolTip(DisplayPathBytes(folder).c_str());
    cover = new CoverView;
    coverStatus = new BStringView("album cover status", "");
    rows = new BListView("album tracks", B_MULTIPLE_SELECTION_LIST);
    rows->SetSelectionMessage(new BMessage(kSelection));
    auto *scroll = new BScrollView("album track list", rows, 0, true, true);
    scroll->SetExplicitMinSize(BSize(340, 180));
    status = new BStringView("album status", B_TRANSLATE("Reading local album…"));
    status->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));
    status->SetTruncation(B_TRUNCATE_END);
    editionStatus = new BStringView("album edition status", "");
    editionStatus->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));
    editionStatus->SetTruncation(B_TRUNCATE_MIDDLE);
    choose = new BButton("album choose edition", B_TRANSLATE("Choose edition…"), new BMessage(kChooseEdition));
    compare = new BButton("album compare edition", B_TRANSLATE("Compare edition"), new BMessage(kCompare));
    lookupCover = new BButton("album edition cover", B_TRANSLATE("Look up cover…"), new BMessage(kEditionCover));
    choose->SetToolTip(B_TRANSLATE("Choose a MusicBrainz release using music recognition (up to 256 files)."));
    lookupCover->SetToolTip(B_TRANSLATE("Look up this release in Cover Art Archive. Do not save the image."));
    for (auto *button : {choose, compare, lookupCover}) button->SetEnabled(false);
    editionResult = new ThemeTextView("album edition result", B_DOCUMENT_BACKGROUND_COLOR,
                                      B_DOCUMENT_TEXT_COLOR);
    editionResult->MakeEditable(false);
    editionResult->SetWordWrap(true);
    editionScroll = new AdaptiveScrollView("edition comparison", editionResult, false);
    editionScroll->SetExplicitMinSize(BSize(0, 80));
    editionScroll->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, 160));
    exportButton = new BButton("album export", B_TRANSLATE("Export Selected Tracks…"), new BMessage(kExport));
    exportButton->SetEnabled(false);
    auto *close = new BButton("album close", B_TRANSLATE("Close"), new BMessage(B_QUIT_REQUESTED));
    BLayoutBuilder::Group<>(this, B_VERTICAL, 8)
        .SetInsets(B_USE_WINDOW_INSETS)
        .AddGroup(B_HORIZONTAL, 10).Add(location).AddGlue().Add(coverStatus).End()
        .AddGroup(B_HORIZONTAL, 10)
          .Add(cover)
          .Add(scroll)
        .End()
        .AddGroup(B_HORIZONTAL, 6)
          .Add(editionStatus).AddGlue().Add(choose).Add(compare).Add(lookupCover)
        .End()
        .Add(editionScroll)
        .Add(status)
        .AddGroup(B_HORIZONTAL, 8).AddGlue().Add(close).Add(exportButton).End();
    GetLayout()->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNLIMITED));
    rows->SetTarget(this);
    cover->Hide();
    editionScroll->Hide();
    StartWatching(BMessenger(be_app), kMusicRecognitionApplied);
    AddShortcut('W', B_COMMAND_KEY, new BMessage(B_QUIT_REQUESTED));
    ResizeTo(840, 490);
    CenterOnScreen();
    PostMessage(kLoad);
  }

  ~AlbumWindow() override {
    if (job) job->cancel = true;
    while (rows->CountItems())
      delete rows->RemoveItem(rows->CountItems() - 1);
  }

  void MessageReceived(BMessage *message) override {
    switch (message->what) {
    case kLoad:
      Load();
      return;
    case kLoaded:
      Render();
      return;
    case B_OBSERVER_NOTICE_CHANGE:
      if (message->GetInt32(B_OBSERVE_WHAT_CHANGE, 0) == kMusicRecognitionApplied) {
        const std::filesystem::path changed(message->GetString("folder", ""));
        if (changed == folder || changed.parent_path() == folder) Load();
      }
      return;
    case kChooseEdition:
      ChooseEdition();
      return;
    case kCompare:
    case kEditionCover:
      Lookup(message->what == kEditionCover);
      return;
    case kCompared:
      if (message->GetInt64("serial", -1) == lookupSerial) FinishComparison();
      return;
    case kSelection:
      exportButton->SetEnabled(pending.empty() && rows->CurrentSelection() >= 0 && MediaPlugin());
      return;
    case kExport:
      try {
        PickDestination();
      } catch (const std::exception &error) {
        pending.clear();
        exportButton->SetEnabled(rows->CurrentSelection() >= 0 && MediaPlugin());
        Status(std::string("Could not open the save dialog: ") + error.what());
      }
      return;
    case kSave:
      if (!pending.empty() && message->GetInt64("album picker", -1) == pickerSerial)
        Save(*message);
      return;
    case B_CANCEL:
      // A native save panel also sends B_CANCEL when it hides after a successful
      // save request. Only a live, matching selection represents cancellation.
      if (!pending.empty() && message->GetInt64("album picker", -1) == pickerSerial) {
        pending.clear();
        exportButton->SetEnabled(rows->CurrentSelection() >= 0 && MediaPlugin());
        Status("Playlist export cancelled.");
      }
      return;
    default:
      BWindow::MessageReceived(message);
    }
  }
};
}

void OpenAlbumWindow(const std::string &folder) {
  (new AlbumWindow(folder))->Show();
}
}
