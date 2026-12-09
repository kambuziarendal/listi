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
#include "FileDetails.h"
#include "FileGrid.h"
#include "MillerColumns.h"
#include "Pane.h"
#include "PathList.h"
#include <LayoutBuilder.h>
#include <MessageFilter.h>
#include <MessageRunner.h>
#include <Screen.h>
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
  PeekWindow(BWindow &owner, BPoint screen, const PaneEntry &entry, bool transient = true)
      : BWindow(BRect(0, 0, 380, 300), B_TRANSLATE("Listi: Folder peek"), transient ? B_BORDERED_WINDOW_LOOK : B_TITLED_WINDOW_LOOK,
                transient ? B_FLOATING_SUBSET_WINDOW_FEEL : B_MODAL_SUBSET_WINDOW_FEEL,
                transient ? B_AVOID_FOCUS | B_NOT_MOVABLE | B_NOT_RESIZABLE : B_CLOSE_ON_ESCAPE),
        path(entry.path), expected{int32(entry.device), entry.node} {
    AddToSubset(&owner);
    const auto frame = BScreen(&owner).Frame();
    // Haiku dismisses its discovery tooltip on a delay. Leave the pointer
    // and its one-line hint clear even when it flips above the pointer.
    const float tipGap = std::max(64.f, 24.f + 3 * be_plain_font->Size());
    const float above = screen.y - frame.top;
    const float below = frame.bottom - screen.y;
    const float height = Bounds().Height();
    const bool putAbove = above >= height + tipGap ||
                          (below < height + tipGap && above > below);
    const float desiredY = putAbove ? screen.y - tipGap - height : screen.y + tipGap;
    MoveTo(std::clamp(screen.x + 16, frame.left, std::max(frame.left, frame.right - Bounds().Width())),
           std::clamp(desiredY, frame.top, std::max(frame.top, frame.bottom - height)));
    if (!transient) CenterIn(owner.Frame());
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

class PeekFilter : public BMessageFilter {
  const bool &commanderKeys;
  BMessenger popup;
  void Close() {
    if (popup.IsValid()) popup.SendMessage(B_QUIT_REQUESTED);
    popup = {};
  }
public:
  explicit PeekFilter(const bool &enabled)
      : BMessageFilter(B_ANY_DELIVERY, B_ANY_SOURCE), commanderKeys(enabled) {}
  ~PeekFilter() { Close(); }
  filter_result Filter(BMessage *m, BHandler **) override {
    if (m->what == B_WINDOW_ACTIVATED && !m->GetBool("active", true))
      Close();
    if (!commanderKeys) {
      if (popup.IsValid()) Close();
      return B_DISPATCH_MESSAGE;
    }
    if ((m->what != B_KEY_DOWN && m->what != B_KEY_UP) || m->GetInt32("key", 0) != B_F3_KEY)
      return B_DISPATCH_MESSAGE;
    if (m->what == B_KEY_UP) {
      if (!popup.IsValid()) return B_DISPATCH_MESSAGE;
      Close();
      return B_SKIP_MESSAGE;
    }
    if (m->GetInt32("modifiers", 0) & (B_COMMAND_KEY | B_OPTION_KEY | B_CONTROL_KEY | B_SHIFT_KEY | B_MENU_KEY))
      return B_DISPATCH_MESSAGE;
    if (popup.IsValid()) return B_SKIP_MESSAGE;
    auto *window = dynamic_cast<BWindow *>(Looper());
    auto *focus = window ? window->CurrentFocus() : nullptr;
    if (!focus || m->GetInt32("be:key_repeat", 0))
      return B_DISPATCH_MESSAGE;
    Pane *keyboardPane = nullptr;
    for (auto *v = focus; v && !keyboardPane; v = v->Parent())
      keyboardPane = dynamic_cast<Pane *>(v);
    if (!keyboardPane || !keyboardPane->FileListContains(focus)) return B_DISPATCH_MESSAGE;
    BPoint point;
    uint32 buttons;
    focus->GetMouse(&point, &buttons, false);
    if (buttons) return B_DISPATCH_MESSAGE;
    const auto screen = focus->ConvertToScreen(point);
    const PaneEntry *entry = nullptr;
    auto *hovered = window->FindView(window->ConvertFromScreen(screen));
    for (auto *v = hovered; v; v = v->Parent()) {
      if (auto *details = dynamic_cast<FileDetails *>(v)) entry = details->EntryAtScreen(screen);
      if (auto *grid = dynamic_cast<FileGrid *>(v)) entry = grid->EntryAtScreen(screen);
      if (auto *columns = dynamic_cast<MillerColumns *>(v)) entry = columns->EntryAtScreen(screen);
      if (auto *pane = dynamic_cast<Pane *>(v)) {
        if (pane->IsScanning() || !pane->LocationValid() ||
            FolderDropTarget(pane->Path(), entry).empty())
          return B_DISPATCH_MESSAGE;
        break;
      }
    }
    if (!entry || entry->device < 0 || entry->node < 0)
      return B_DISPATCH_MESSAGE;
    for (auto *v = hovered; v; v = v->Parent()) {
      if (v->ToolTip()) {
        v->HideToolTip();
        break;
      }
    }
    auto *peek = new PeekWindow(*window, screen, *entry);
    popup = BMessenger(peek);
    peek->Show();
    return B_SKIP_MESSAGE;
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
    (new PeekWindow(owner, owner.Frame().LeftTop(), *pane.ExportModel().OnlySelected(), false))->Show();
}
BMessageFilter *CreateFolderPeekFilter(const bool &enabled) { return new PeekFilter(enabled); }
}
