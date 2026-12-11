// SPDX-License-Identifier: MIT
#include "FolderPeek.h"
#include "AlbumArtwork.h"
#include "VirtualFile.h"
#include <Application.h>
#include <Bitmap.h>
#include <filesystem>
#include <mutex>
#include "FolderDropTarget.h"
#include "DirectoryScanner.h"
#include "Pane.h"
#include "PathList.h"
#include <LayoutBuilder.h>
#include <MessageRunner.h>
#include <StringView.h>
#include <TextView.h>
#include <Window.h>
#include <algorithm>
#include <Catalog.h>

#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "FolderPeek"


namespace Listi {
namespace {
constexpr uint32 kCheckDelivery = 'pkck';
constexpr uint32 kCoverReady = 'pkcv';

struct PeekArt {
  std::mutex lock;
  std::unique_ptr<BBitmap> bitmap;
  bool fromEdition = false;
};

class ArtworkReader : public ReadWorker {
  const std::string path;
  const NodeIdentity expected;
  const BMessenger target;
  std::shared_ptr<std::atomic<int64>> generation;
  std::shared_ptr<PeekArt> art;
public:
  ArtworkReader(const std::string &path, NodeIdentity expected, BMessenger target,
                std::shared_ptr<std::atomic<int64>> generation, std::shared_ptr<PeekArt> art)
      : ReadWorker("peek artwork"), path(path), expected(expected), target(target),
        generation(std::move(generation)), art(std::move(art)) {}
  void MessageReceived(BMessage *message) override {
    if (message->what != kScan) return ReadWorker::MessageReceived(message);
    TransferControl control;
    control.proceed = [this] { return generation->load() == 1; };
    try {
      bool fromEdition;
      auto image = ReadPeekCover(path, expected.device, expected.inode, control, fromEdition);
      if (!image || !control.proceed()) return;
      {
        std::lock_guard<std::mutex> lock(art->lock);
        art->bitmap = std::move(image);
        art->fromEdition = fromEdition;
      }
      BMessage ready(kCoverReady);
      target.SendMessage(&ready, (BHandler *)nullptr, 0);
    } catch (const std::exception &) {
      // Read errors, folder replacement and cancellation all leave a plain listing.
    }
  }
};

// A read-only BTextView normally negotiates height from its current text.
// The initial one-line loading message must not size the listing viewport.
class PeekContents : public BTextView {
public:
  PeekContents() : BTextView("peek contents") {
    MakeEditable(false);
    MakeSelectable(false);
    SetWordWrap(false);
    SetExplicitAlignment(BAlignment(B_ALIGN_USE_FULL_WIDTH, B_ALIGN_USE_FULL_HEIGHT));
  }
  bool HasHeightForWidth() override { return false; }
};

class PeekWindow : public BWindow {
  BTextView *contents;
  CoverView *cover;
  const std::string path;
  std::shared_ptr<PeekArt> art = std::make_shared<PeekArt>();
  ReadWorker *artReader = nullptr;
  bool editionChanged = false;
  NodeIdentity expected;
  ReadWorker *reader = nullptr;
  std::shared_ptr<std::atomic<int64>> generation = std::make_shared<std::atomic<int64>>(1);
  std::shared_ptr<DirectoryScanDelivery> delivery = std::make_shared<DirectoryScanDelivery>();
  std::unique_ptr<BMessageRunner> timer;
  ScanRows received;
  std::vector<std::string> names;
public:
  PeekWindow(BWindow &owner, const PaneEntry &entry)
      : BWindow(BRect(0, 0, 380, 300), B_TRANSLATE("Listi: Folder peek"), B_TITLED_WINDOW_LOOK,
                B_MODAL_SUBSET_WINDOW_FEEL, B_CLOSE_ON_ESCAPE),
        path(entry.path), expected{int32(entry.device), entry.node} {
    AddToSubset(&owner);
    CenterIn(owner.Frame());
    auto title = new BStringView("peek title", DisplayPathBytes(entry.path).c_str());
    title->SetTruncation(B_TRUNCATE_MIDDLE);
    title->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, title->PreferredSize().height));
    contents = new PeekContents;
    contents->SetText(B_TRANSLATE("Reading folder…"));
    cover = new CoverView("peek cover", 88);
    cover->SetToolTip(B_TRANSLATE("Album artwork"));
    BLayoutBuilder::Group<>(this, B_VERTICAL, 4).SetInsets(8).Add(title, 0)
        .AddGroup(B_HORIZONTAL, 6).Add(cover, 0).Add(contents).End();
    cover->Hide();
    StartWatching(BMessenger(be_app), kMusicRecognitionApplied);
    reader = CreateDirectoryScanner(BMessenger(this), generation, delivery);
    BMessage scan(kScan), check(kCheckDelivery);
    scan.AddInt64("serial", 1);
    scan.AddString("path", entry.path.c_str());
    scan.AddBool("icons", false);
    scan.AddInt32("previewLimit", 12);
    timer = std::make_unique<BMessageRunner>(BMessenger(this), &check, 250000);
    if (!StartReadWorker(reader) || timer->InitCheck() != B_OK || reader->PostMessage(&scan) != B_OK)
      Finish("Folder unavailable.");
  }
  ~PeekWindow() {
    ++*generation;
    RetireReadWorker(reader);
    RetireReadWorker(artReader);
  }
  void Finish(const std::string &text) {
    timer.reset();
    contents->SetText(text.c_str());
  }
  void MessageReceived(BMessage *m) override {
    if (m->what == kRows) {
      received.Read(*m, "entry", [&](const BMessage &row) {
        if (!row.GetBool("parent", false))
          names.push_back(DisplayPathBytes(row.GetString("name", "")) +
                          (row.GetBool("directory", false) ? "/" : ""));
      });
    } else if (m->what == kScanDone) {
      if (m->HasString("error") || !received.Complete(*m) ||
          m->GetInt64("folderDevice", -1) != expected.device ||
          m->GetInt64("folderNode", -1) != expected.inode) {
        Finish("Folder unavailable or changed.");
        return;
      }
      std::sort(names.begin(), names.end());
      std::string text;
      for (const auto &name : names)
        text += name + "\n";
      if (m->GetBool("limited", false)) text += "More entries…\n";
      if (m->HasString("inspectionWarning")) text += "Some entries could not be read.";
      Finish(text.empty() ? "Empty folder." : text);
      if (!artReader && !names.empty()) {
        artReader = new ArtworkReader(path, expected, BMessenger(this), generation, art);
        if (StartReadWorker(artReader)) artReader->PostMessage(kScan);
      }
    } else if (m->what == kCoverReady) {
      std::lock_guard<std::mutex> lock(art->lock);
      if (art->bitmap && !(art->fromEdition && editionChanged)) {
        cover->SetCover(art->bitmap.get());
        cover->Show();
      }
    } else if (m->what == B_OBSERVER_NOTICE_CHANGE &&
               m->GetInt32(B_OBSERVE_WHAT_CHANGE, 0) == kMusicRecognitionApplied) {
      const std::filesystem::path changed(m->GetString("folder", ""));
      if (changed == path || changed.parent_path() == path) {
        editionChanged = true;
        std::lock_guard<std::mutex> lock(art->lock);
        if (art->fromEdition && !cover->IsHidden(cover)) cover->Hide();
      }
    } else if (m->what == kCheckDelivery) {
      if (delivery->failedSerial.load() == 1) Finish("Folder unavailable.");
    } else {
      BWindow::MessageReceived(m);
    }
  }
};

}
bool CanPeekSelectedFolder(const Pane &pane) {
  const auto *entry = pane.ExportModel().OnlySelected();
  return pane.SelectionRevision() >= 0 && entry && entry->device >= 0 && entry->node >= 0 &&
         !FolderDropTarget(pane.Path(), entry).empty();
}
void PeekSelectedFolder(BWindow &owner, const Pane &pane) {
  if (CanPeekSelectedFolder(pane))
    (new PeekWindow(owner, *pane.ExportModel().OnlySelected()))->Show();
}
}
