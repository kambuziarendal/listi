// SPDX-License-Identifier: MIT
#include "PluginLoader.h"
#include "MediaFolderKindWindow.h"
#include "MediaFolderKind.h"
#include "AlbumWindow.h"
#include "DisplayPathBytes.h"
#include "EbookFolderPreview.h"
#include "ReadWorker.h"
#include "SpokenWindow.h"
#include "WrappedLabel.h"
#include "ViewVisibility.h"
#include <MenuBar.h>
#include <Button.h>
#include <LayoutBuilder.h>
#include <Messenger.h>
#include <ScrollView.h>
#include <StringView.h>
#include <Window.h>
#include <array>
#include <memory>
#include <stdexcept>
#include <Catalog.h>

#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "MediaFolderKindWindow"


namespace Listi {
namespace {
using Kind = MediaFolderKind;
constexpr std::array<Kind, 7> choices{Kind::Music, Kind::Podcast, Kind::Audiobook,
                                      Kind::Video, Kind::Movies, Kind::Series, Kind::Ebook};
constexpr uint32 kInspect = 'mfis', kApply = 'mfap', kOpen = 'mfop', kResult = 'mfre',
                 kSelectBook = 'mfbs';

const char *OpenLabel(const MediaFolderInspection &shown, bool organizer) {
  const Kind kind = shown.stored;
  if (kind == Kind::Ebook && shown.ebookCollection) return "Open in Inspector";
  if (shown.videoCollection && organizer && (kind == Kind::Movies || kind == Kind::Series))
    return "Open media organizer";
  if (shown.contents != LocalMediaKind::Audio) return nullptr;
  switch (kind) {
    case Kind::Music: return "Open album panel";
    case Kind::Podcast: return "Open podcasts";
    case Kind::Audiobook: return "Open audiobooks";
    default: return nullptr;
  }
}

// The window and its reader exchange immutable inspections, not window pointers.
// In particular the member list does not need to fit in a BMessage.
struct Review {
  std::shared_ptr<const MediaFolderInspection> snapshot;
};

class FolderReader : public ReadWorker {
  const std::string path;
  const int64 device, node;
  BMessenger target;
  std::shared_ptr<Review> review;

  MediaFolderInspection Inspect() const {
    auto current = InspectMediaFolder(path);
    if (current.folder.st_dev != device || current.folder.st_ino != node)
      throw std::runtime_error("The original folder is no longer at this path.");
    return current;
  }
public:
  FolderReader(std::string folder, int64 dev, int64 ino, BMessenger window, std::shared_ptr<Review> shared)
      : ReadWorker("Folder media inspector"), path(std::move(folder)), device(dev),
        node(ino), target(window), review(std::move(shared)) {}

  void MessageReceived(BMessage *msg) override {
    if (msg->what != kInspect && msg->what != kApply && msg->what != kOpen) {
      ReadWorker::MessageReceived(msg);
      return;
    }
    BMessage result(kResult);
    auto shown = std::atomic_load(&review->snapshot);
    try {
      if (msg->what == kApply) {
        const auto kind = Kind(msg->GetInt32("kind", -1));
        if (!shown || !shown->Allows(kind))
          throw std::runtime_error("This label cannot be applied to the folder.");
        ApplyMediaFolderKind(*shown, kind);
      }
      if (msg->what == kOpen && shown && shown->stored == Kind::Ebook) {
        const char *leaf = msg->GetString("book", "");
        if (!shown->ebookCollection || !shown->members.count(leaf))
          throw std::runtime_error("Select a book from this folder.");
        if (InterruptedVolumes().ContainsDevice(device) || InterruptedVolumes().Contains(path))
          throw std::runtime_error(kUnavailableVolumeText);
        VerifyMediaFolderInspection(*shown);
        result.AddString("book", leaf);
        result.AddBool("open", true);
      } else {
        const Kind previous = shown ? shown->stored : Kind::None;
        shown = std::make_shared<const MediaFolderInspection>(Inspect());
        result.AddBool("open", msg->what == kOpen && previous == shown->stored);
      }
    } catch (const std::exception &e) {
      shown.reset();
      result.AddString("error", e.what());
    }
    std::atomic_store(&review->snapshot, std::move(shown));
    target.SendMessage(&result);
  }
};

class MediaFolderWindow : public BWindow {
  const std::string path;
  const int64 device, node;
  const int side;
  BMessenger owner;
  const bool organizer;
  ReadWorker *reader = nullptr;
  BStringView *saved, *status;
  std::array<BButton *, choices.size()> buttons;
  BButton *remove, *open;
  std::shared_ptr<Review> review = std::make_shared<Review>();
  std::shared_ptr<const MediaFolderInspection> displayed;
  EbookTitleList *books;
  BScrollView *bookScroll;
  bool pending = true;
  bool writing = false;

  void Disable() {
    pending = true;
    for (auto *button : buttons) button->SetEnabled(false);
    remove->SetEnabled(false);
    open->SetEnabled(false);
  }

  void ShowBooks(const std::shared_ptr<const MediaFolderInspection> &snapshot) {
    if (displayed == snapshot) return;
    displayed = snapshot;
    const bool selecting = displayed && displayed->stored == Kind::Ebook && displayed->ebookCollection;
    if (!books->Present(selecting ? displayed.get() : nullptr)) displayed.reset();
    SetViewVisible(bookScroll, selecting && displayed);
  }

  void Present(const BMessage &result) {
    writing = false;
    ShowBooks(std::atomic_load(&review->snapshot));
    if (!displayed) {
      saved->SetText(B_TRANSLATE("Saved type: Not verified"));
      status->SetText(result.GetString("error", "Cannot show every book. Reopen the folder to try again."));
      Disable();
      return;
    }
    pending = false;
    const auto stored = displayed->stored;
    saved->SetText((std::string("Saved type: ") + MediaFolderKindName(stored)).c_str());
    const auto contents = displayed->contents;
    const bool collection = displayed->videoCollection;
    const char *notice = contents == LocalMediaKind::Audio ? "All entries are audio files." :
        contents == LocalMediaKind::Video ? "All entries are video files." :
        collection ? "Video files with matching companion files. Choose Movies or Series." :
        "No compatible media collection found.";
    if (displayed->ebookCollection)
      notice = stored == Kind::Ebook ? "Select a book to inspect." : "All entries are supported ebooks.";
    if (stored == Kind::Foreign) notice = "The existing attribute is not a Listi label. It was left unchanged.";
    else if (!displayed->writable) notice = "This folder is read-only.";
    status->SetText(notice);
    for (size_t i = 0; i < buttons.size(); ++i)
      buttons[i]->SetEnabled(displayed->Allows(choices[i]));
    remove->SetEnabled(displayed->Allows(Kind::None));
    const char *openLabel = OpenLabel(*displayed, organizer);
    open->SetLabel(openLabel ? openLabel : B_TRANSLATE("Open saved view"));
    const bool needsMedia = openLabel && stored != Kind::Ebook;
    const auto issue = needsMedia ? PluginIssue(Capability::Media) : std::string();
    if (!issue.empty()) status->SetText(issue.c_str());
    const bool canOpen = openLabel && issue.empty();
    open->SetEnabled(canOpen && (stored != Kind::Ebook || books->SelectedLeaf()));
    SetViewVisible(open, openLabel != nullptr);
    if (canOpen && result.GetBool("open", false)) {
      if (stored == Kind::Ebook) {
        if (!OpenBookInspector(*displayed, result.GetString("book", "")))
          status->SetText(B_TRANSLATE("The selected book changed. Reopen the folder before inspecting it."));
      } else if (stored == Kind::Audiobook || stored == Kind::Podcast)
        OpenSpokenWindow(path, stored == Kind::Podcast);
      else {
        BMessage request(stored == Kind::Music ? kAlbumPanel : kOpenMediaOrganizer);
        request.AddString("path", path.c_str());
        request.AddString("type", MediaFolderKindName(stored));
        request.AddInt64("device", device);
        request.AddInt64("node", node);
        if (request.AddInt32("mediaPane", side) != B_OK || owner.SendMessage(&request) != B_OK)
          status->SetText(B_TRANSLATE("The browser is no longer available to open the organizer."));
      }
    }
  }

public:
  MediaFolderWindow(BWindow *owner, const std::string &folder, int64 device, int64 node, int side)
      : BWindow(BRect(0, 0, 510, 165), B_TRANSLATE("Folder media type"), B_TITLED_WINDOW,
                B_AUTO_UPDATE_SIZE_LIMITS | B_CLOSE_ON_ESCAPE), path(folder),
        device(device), node(node), side(side), owner(owner), organizer(owner->KeyMenuBar() &&
          owner->KeyMenuBar()->FindItem(kOpenMediaOrganizer) != nullptr) {
    saved = new BStringView("media saved type", B_TRANSLATE("Saved type: Checking…"));
    status = new BStringView("media status", B_TRANSLATE("Checking folder contents…"));
    auto layout = BLayoutBuilder::Group<>(this, B_VERTICAL, 7);
    layout.SetInsets(10).Add(new WrappedLabel("media folder path", DisplayPathBytes(path).c_str()));
    layout.Add(saved).Add(status);
    auto audioRow = layout.AddGroup(B_HORIZONTAL, 6);
    audioRow.Add(new BStringView(nullptr, B_TRANSLATE("Audio labels:")));
    auto videoRow = layout.AddGroup(B_HORIZONTAL, 6);
    videoRow.Add(new BStringView(nullptr, B_TRANSLATE("Video labels:")));
    auto bookRow = layout.AddGroup(B_HORIZONTAL, 6);
    bookRow.Add(new BStringView(nullptr, B_TRANSLATE("Book label:")));
    for (size_t i = 0; i < choices.size(); ++i) {
      const char *name = MediaFolderKindName(choices[i]);
      auto *message = new BMessage(kApply);
      message->AddInt32("kind", int32(choices[i]));
      buttons[i] = new BButton((std::string("media ") + name).c_str(), name, message);
      if (choices[i] == Kind::Ebook) bookRow.Add(buttons[i]);
      else (i < 3 ? audioRow : videoRow).Add(buttons[i]);
    }
    books = new EbookTitleList();
    books->SetSelectionMessage(new BMessage(kSelectBook));
    bookScroll = new BScrollView("media book list", books, 0, false, true);
    bookScroll->SetExplicitMinSize(BSize(220, 85));
    layout.Add(bookScroll);
    bookScroll->Hide();
    books->SetTarget(this);
    auto *clear = new BMessage(kApply);
    clear->AddInt32("kind", int32(Kind::None));
    remove = new BButton("media remove", B_TRANSLATE("Remove label"), clear);
    open = new BButton("media open", B_TRANSLATE("Open saved view"), new BMessage(kOpen));
    layout.AddGroup(B_HORIZONTAL, 6).Add(remove).AddGlue().Add(open).End();
    Disable();
    open->Hide();
    CenterIn(owner->Frame());
    MoveOnScreen();
    reader = new FolderReader(path, device, node, BMessenger(this), review);
    if (!StartReadWorker(reader) || reader->PostMessage(kInspect) != B_OK)
      status->SetText(B_TRANSLATE("Cannot start folder inspection."));
  }

  ~MediaFolderWindow() override { RetireReadWorker(reader); }
  bool QuitRequested() override { return !writing; }
  void MessageReceived(BMessage *msg) override {
    if (msg->what == kResult) { Present(*msg); return; }
    if (msg->what == kSelectBook) {
      if (!pending && displayed && displayed->stored == Kind::Ebook && displayed->ebookCollection)
        open->SetEnabled(books->SelectedLeaf() != nullptr);
      return;
    }
    if (msg->what != kOpen && msg->what != kApply) {
      BWindow::MessageReceived(msg);
      return;
    }
    bool allowed = open->IsEnabled() && msg->what == kOpen;
    if (msg->what == kApply) {
      const auto kind = Kind(msg->GetInt32("kind", -1));
      allowed = kind == Kind::None && remove->IsEnabled();
      for (size_t i = 0; i < choices.size(); ++i)
        if (choices[i] == kind) allowed = buttons[i]->IsEnabled();
    }
    if (!allowed) return;
    BMessage request(*msg);
    request.RemoveName("book");
    if (msg->what == kOpen && displayed && displayed->stored == Kind::Ebook) {
      const char *leaf = books->SelectedLeaf();
      if (!leaf || request.AddString("book", leaf) != B_OK) return;
    }
    Disable();
    status->SetText(B_TRANSLATE("Checking folder contents…"));
    writing = msg->what == kApply;
    if (!reader || reader->PostMessage(&request) != B_OK) {
      writing = false;
      status->SetText(B_TRANSLATE("Cannot contact folder inspector."));
    }
  }
};
}
void OpenMediaFolderKindWindow(BWindow *owner, const std::string &path,
                               int64 device, int64 node, int side) {
  (new MediaFolderWindow(owner, path, device, node, side))->Show();
}
}
