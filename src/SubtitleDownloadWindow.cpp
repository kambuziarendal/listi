// SPDX-License-Identifier: MIT
#include "SubtitleDownloadWindow.h"
#include "SubtitleDownload.h"
#include "DisplayPathBytes.h"
#include "MediaFolderKind.h"
#include "ReadWorker.h"
#include "VirtualFile.h"
#include "ViewVisibility.h"
#include "WrappedLabel.h"
#include <Button.h>
#include <LayoutBuilder.h>
#include <ListView.h>
#include <MenuField.h>
#include <MenuItem.h>
#include <Messenger.h>
#include <PopUpMenu.h>
#include <ScrollView.h>
#include <StringItem.h>
#include <TextControl.h>
#include <Window.h>
#include <fs_info.h>
#include <algorithm>
#include <atomic>
#include <filesystem>
#include <memory>
#include <stdexcept>
#include <string_view>
#include <vector>
#include <Catalog.h>

#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "SubtitleDownloadWindow"


namespace Listi {
namespace {
constexpr uint32 kCheck = 'suck', kEdit = 'sued', kFind = 'sutl', kGet = 'sugt',
                 kSearch = 'susa', kProvider = 'supr', kSelected = 'susl', kSave = 'susv', kFinished = 'sufn';

struct Video {
  std::string path;
  struct stat file{}, folder{};
  bool Current() const {
    struct stat now{}, parent{};
    return lstat(std::filesystem::path(path).parent_path().c_str(), &parent) == 0 &&
        S_ISDIR(parent.st_mode) && parent.st_dev == folder.st_dev && parent.st_ino == folder.st_ino &&
        lstat(path.c_str(), &now) == 0 && SameLocalRevision(file, now);
  }
};

struct Result {
  std::string error, vtt, title, language, track;
  bool archive = false;
  std::vector<std::string> matches;
  std::vector<ArchiveSubtitleItem> items;
};
struct Transfer {
  std::atomic<bool> closed{false};
  std::shared_ptr<const Result> result;
};

// Read-only worker. A closed window can discard any late network response;
// creating a file is possible only from the window's separate Save action.
class Reader : public ReadWorker {
public:
  Reader(Video video, BMessenger target, std::shared_ptr<Transfer> transfer)
      : ReadWorker("Subtitle reader"), video(std::move(video)), target(target),
        transfer(std::move(transfer)) {}
  void MessageReceived(BMessage *m) override {
    if (m->what != kCheck && m->what != kSearch && m->what != kFind && m->what != kGet) {
      ReadWorker::MessageReceived(m);
      return;
    }
    auto result = std::make_shared<Result>();
    try {
      if (!video.Current()) throw std::runtime_error("The selected video or folder changed.");
      if (transfer->closed.load()) return;
      if (m->what == kCheck) {
        if (ClassifyLocalMediaFile(video.path, video.file) != LocalMediaKind::Video)
          throw std::runtime_error("Select a local file with a video track.");
      } else {
        result->title = m->GetString("title", "");
        result->language = m->GetString("language", "");
        result->archive = m->GetBool("archive", false);
        result->track = m->GetString("track", "");
        if (m->what == kSearch) {
          result->items = SearchArchiveItems(result->title, result->language);
        } else if (m->what == kFind) {
          result->matches = result->archive ? FindArchiveSubtitles(result->title, result->language) :
                                              FindCommonsTitles(result->title, result->language);
        } else {
          result->vtt = result->archive ? FetchArchiveVtt(result->title, result->track, result->language) :
                                          FetchCommonsVtt(result->title, result->language);
        }
        if (!video.Current()) throw std::runtime_error("The selected video or folder changed.");
      }
    } catch (const std::exception &e) { result->error = e.what(); }
    if (transfer->closed.load()) return;
    std::atomic_store(&transfer->result, std::shared_ptr<const Result>(std::move(result)));
    BMessage done(kFinished);
    done.AddInt32("request", m->what);
    target.SendMessage(&done);
  }
private:
  Video video;
  BMessenger target;
  std::shared_ptr<Transfer> transfer;
};

// Only show rights and credit lines in the provider-added first NOTE, not
// arbitrary caption text. The full source links remain in the saved VTT.
std::string CreditPreview(std::string_view text) {
  const auto start = text.find("\nNOTE ");
  if (start == text.npos) return {};
  text.remove_prefix(start + 1);
  std::string credits;
  while (!text.empty()) {
    auto end = text.find('\n');
    auto line = text.substr(0, end);
    if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
    if (line.empty()) break;
    if (line.find("NOTE Subtitle text by Wikimedia Commons contributors.") == 0)
      credits += "\nSubtitle text by Wikimedia Commons contributors.";
    else if (line.find("Credited creator: ") == 0 || line.find("Item rights link: ") == 0 ||
             line.find("Item rights: ") == 0 || line.find("Commons text license: ") == 0 ||
             line.find("Subtitle creator: ") == 0 || line.find("Subtitle rights link: ") == 0 ||
             line.find("Subtitle rights: ") == 0 || line == "No rights information supplied by the item.") {
      constexpr size_t maxPreview = 180;
      size_t keep = std::min(line.size(), maxPreview);
      // Avoid splitting a multibyte character in long provider declarations.
      while (keep < line.size() && (static_cast<unsigned char>(line[keep]) & 0xc0) == 0x80) --keep;
      credits += "\n" + std::string(line.substr(0, keep));
      if (keep < line.size()) credits += "…";
    }
    if (end == text.npos) break;
    text.remove_prefix(end + 1);
  }
  return credits;
}

class Window : public BWindow {
public:
  explicit Window(Video selected)
      : BWindow(BRect(0, 0, 550, 330), B_TRANSLATE("Download subtitles"), B_TITLED_WINDOW,
                B_AUTO_UPDATE_SIZE_LIMITS | B_CLOSE_ON_ESCAPE), video(std::move(selected)) {
    auto layout = BLayoutBuilder::Group<>(this, B_VERTICAL, 6);
    layout.SetInsets(10);
    layout.Add(new WrappedLabel("subtitle video", ("Video: " + DisplayPathBytes(video.path)).c_str()));
    auto *sources = new BPopUpMenu("Subtitle source");
    for (const char *label : {"Wikimedia Commons", "Internet Archive"})
      sources->AddItem(new BMenuItem(label, new BMessage(kProvider)));
    sources->ItemAt(0)->SetMarked(true);
    source = new BMenuField("subtitle source", B_TRANSLATE("Source:"), sources);
    layout.Add(source);
    sources->SetTargetForItems(this);
    title = new BTextControl("subtitle title", B_TRANSLATE("Commons file title:"), "", nullptr);
    language = new BTextControl("subtitle language", B_TRANSLATE("Language code:"), "en", nullptr);
    for (auto *field : {title, language}) field->SetModificationMessage(new BMessage(kEdit));
    layout.Add(title).Add(language);
    search = new BButton("subtitle archive search", B_TRANSLATE("Search Archive titles"), new BMessage(kSearch));
    find = new BButton("subtitle find", B_TRANSLATE("Find Commons titles"), new BMessage(kFind));
    fetch = new BButton("subtitle fetch", B_TRANSLATE("Download"), new BMessage(kGet));
    layout.AddGroup(B_HORIZONTAL, 6).Add(search).Add(find).Add(fetch).AddGlue().End();
    titles = new BListView("subtitle matches", B_SINGLE_SELECTION_LIST);
    titles->SetSelectionMessage(new BMessage(kSelected));
    results = new BScrollView("subtitle results", titles, 0, true, true);
    results->SetExplicitMinSize(BSize(320, 72));
    layout.Add(results);
    results->Hide();
    destination = new WrappedLabel("subtitle destination", "");
    status = new WrappedLabel("subtitle status", B_TRANSLATE("Checking the selected video…"));
    save = new BButton("subtitle save", B_TRANSLATE("Save subtitle"), new BMessage(kSave));
    layout.Add(destination).Add(status).AddGroup(B_HORIZONTAL, 6).AddGlue()
        .Add(new BButton("subtitle close", B_TRANSLATE("Close"), new BMessage(B_QUIT_REQUESTED))).Add(save);
    SourceControls();
    reader = new Reader(video, BMessenger(this), transfer);
    if (!StartReadWorker(reader) || reader->PostMessage(kCheck) != B_OK)
      status->SetMessage("Cannot start the subtitle reader.");
    Update();
    CenterOnScreen();
  }
  ~Window() override {
    transfer->closed.store(true);
    RetireReadWorker(reader);
    ClearTitles();
  }
  void MessageReceived(BMessage *m) override {
    switch (m->what) {
      case kProvider:
        if (!pending && archive != source->Menu()->ItemAt(1)->IsMarked()) {
          archive = !archive;
          title->SetText("");
          ClearTitles();
          ready.reset();
          SourceControls();
          Update();
        }
        return;
      case kFinished: Finished(m->GetInt32("request", 0)); return;
      case kEdit:
        if (title->Text() != inputTitle || language->Text() != inputLanguage) {
          ready.reset();
          ClearTitles();
          if (checked && !pending) status->SetMessage(Notice());
          Update();
        }
        return;
      case kSelected: {
        if (pending || listedTitle != title->Text() || listedLanguage != language->Text()) return;
        const auto index = titles->CurrentSelection();
        auto *row = dynamic_cast<BStringItem *>(titles->ItemAt(index));
        ready.reset();
        if (choosingItem) {
          status->SetMessage(row ? ("Selected: " + std::string(row->Text()) +
              ". Choose Find subtitle tracks.").c_str() : "Choose the exact Archive item.");
        } else if (row && !archive) {
          title->SetText(row->Text());
          listedTitle = title->Text();
          status->SetMessage("Commons file selected. Choose Download.");
        } else if (archive) {
          status->SetMessage(row ? "Track selected. Choose Download." : Notice());
        }
        Update();
        return;
      }
      case kSearch: case kFind: case kGet: Request(m->what); return;
      case kSave: Save(); return;
      default: BWindow::MessageReceived(m);
    }
  }

private:
  const char *Notice() const {
    return archive ? "Search for a public film title, or enter an Archive item ID and choose Find subtitle tracks." :
                     "Enter a public file title, such as Sintel movie 4K.webm, or search by prefix.";
  }
  void SourceControls() {
    SetViewVisible(search, archive);
    title->SetLabel(archive ? B_TRANSLATE("Public title or item ID:") : B_TRANSLATE("Commons file title:"));
    title->SetToolTip(archive ? "Title: Sintel. Direct item ID: sintel_esp." : "Example: Sintel movie 4K.webm");
    find->SetLabel(archive ? B_TRANSLATE("Find subtitle tracks") : B_TRANSLATE("Find Commons titles"));
    status->SetMessage(checked ? Notice() : "Checking the selected video…");
  }
  std::string SelectedTrack() const {
    if (!archive || choosingItem || listedTitle != title->Text() || listedLanguage != language->Text()) return {};
    auto *item = dynamic_cast<BStringItem *>(titles->ItemAt(titles->CurrentSelection()));
    return item ? item->Text() : "";
  }
  void ClearTitles() {
    choosingItem = false;
    items.clear();
    listedTitle.clear();
    listedLanguage.clear();
    while (titles->CountItems()) delete titles->RemoveItem(titles->CountItems() - 1);
    SetViewVisible(results, false);
  }
  void Update() {
    inputTitle = title->Text();
    inputLanguage = language->Text();
    const auto videoPath = std::filesystem::path(video.path);
    bool valid = false;
    try {
      auto leaf = SubtitleLeaf(videoPath.filename().string(), inputLanguage);
      destination->SetMessage(("Save as: " + DisplayPathBytes((videoPath.parent_path() / leaf).string())).c_str());
      valid = true;
    } catch (const std::exception &e) { destination->SetMessage(e.what()); }
    const bool edit = checked && !pending;
    SetViewVisible(results, edit && titles->CountItems() > 0);
    source->SetEnabled(edit);
    title->SetEnabled(edit);
    language->SetEnabled(edit);
    const bool canLookUp = edit && valid && !inputTitle.empty();
    search->SetEnabled(archive && canLookUp);
    find->SetEnabled(canLookUp && (!choosingItem || titles->CurrentSelection() >= 0));
    fetch->SetEnabled(find->IsEnabled() && (!archive || !SelectedTrack().empty()));
    save->SetEnabled(edit && ready && !ready->vtt.empty());
  }
  void Request(uint32 action) {
    auto *button = action == kSearch ? search : action == kFind ? find : fetch;
    if (!checked || pending || !button->IsEnabled()) return;
    const auto track = SelectedTrack();
    if (action == kGet && archive && track.empty()) return;
    ready.reset();
    if (action == kFind && choosingItem) {
      const auto index = titles->CurrentSelection();
      if (listedTitle != title->Text() || listedLanguage != language->Text() ||
          index < 0 || static_cast<size_t>(index) >= items.size()) return;
      title->SetText(items[index].id.c_str());
    }
    if (action != kGet) ClearTitles();
    BMessage request(action);
    request.AddBool("archive", archive);
    request.AddString("track", track.c_str());
    request.AddString("title", title->Text());
    request.AddString("language", language->Text());
    if (reader && reader->PostMessage(&request) == B_OK) {
      pending = true;
      status->SetMessage(action == kGet ? "Downloading timed text…" : "Looking for matches…");
    } else status->SetMessage("Cannot contact the subtitle reader.");
    Update();
  }
  void Finished(uint32 action) {
    pending = false;
    auto output = std::atomic_exchange(&transfer->result, std::shared_ptr<const Result>{});
    if (!output) return;
    if (!output->error.empty()) status->SetMessage(output->error.c_str());
    else if (action != kCheck && (output->title != title->Text() || output->language != language->Text() ||
             archive != output->archive || (archive && action == kGet && output->track != SelectedTrack()))) {
      ready.reset();
      ClearTitles();
      status->SetMessage("The request changed. Download again to use the new selection.");
    } else if (action == kCheck) {
      checked = true;
      status->SetMessage(Notice());
    } else if (action == kFind || action == kSearch) {
      listedTitle = output->title;
      listedLanguage = output->language;
      choosingItem = action == kSearch;
      if (choosingItem) {
        for (const auto &match : output->items) {
          if (AddMatch(match.title + " [" + match.id + "]")) items.push_back(match);
        }
        status->SetMessage(items.empty() ? "No matching Archive items." :
            "Choose the exact Archive title and item ID, then find its tracks.");
      } else {
        for (const auto &match : output->matches) AddMatch(match);
        status->SetMessage(!titles->CountItems() ? "No matching subtitles in this language." :
            archive ? "Select a subtitle track, then choose Download." :
                      "Select a Commons title, then choose Download.");
      }
    } else {
      ready = output;
      const auto &name = output->archive ? output->track : output->title;
      status->SetMessage(("Downloaded: " + DisplayPathBytes(name) + ". Choose Save subtitle to create the file shown above." +
                          CreditPreview(output->vtt)).c_str());
    }
    Update();
  }
  bool AddMatch(const std::string &text) {
    auto item = std::make_unique<BStringItem>(text.c_str());
    if (!titles->AddItem(item.get())) return false;
    item.release();
    return true;
  }
  void Save() {
    if (!checked || pending || !ready || ready->vtt.empty() ||
        ready->title != title->Text() || ready->language != language->Text() ||
        ready->archive != archive || (archive && ready->track != SelectedTrack())) return;
    try {
      SaveSubtitle(video.path, video.file, video.folder, ready->language, ready->vtt);
      ready.reset();
      status->SetMessage("Subtitle saved. The video was not changed.");
    } catch (const std::exception &e) { status->SetMessage(e.what()); }
    Update();
  }

  Video video;
  ReadWorker *reader = nullptr;
  std::shared_ptr<Transfer> transfer = std::make_shared<Transfer>();
  std::shared_ptr<const Result> ready;
  BMenuField *source;
  BTextControl *title, *language;
  BListView *titles;
  BScrollView *results;
  WrappedLabel *destination, *status;
  std::vector<ArchiveSubtitleItem> items;
  BButton *search, *find, *fetch, *save;
  bool checked = false, pending = true, archive = false, choosingItem = false;
  std::string inputTitle, inputLanguage, listedTitle, listedLanguage;
};
}

void OpenSubtitleDownloadWindow(const std::string &folder, dev_t parentDevice, ino_t parentNode,
                                const std::string &path, dev_t device, ino_t node) {
  fs_info volume{};
  const std::filesystem::path file(path);
  Video video{path};
  if (!file.is_absolute() || file.parent_path() != folder || fs_stat_dev(device, &volume) != 0 ||
      (volume.flags & B_FS_IS_SHARED) || lstat(folder.c_str(), &video.folder) != 0 ||
      !S_ISDIR(video.folder.st_mode) || video.folder.st_dev != parentDevice ||
      video.folder.st_ino != parentNode || lstat(path.c_str(), &video.file) != 0 ||
      !S_ISREG(video.file.st_mode) || video.file.st_dev != device || video.file.st_ino != node)
    throw std::runtime_error("Select one unchanged video in an ordinary local folder.");
  (new Window(std::move(video)))->Show();
}
}
