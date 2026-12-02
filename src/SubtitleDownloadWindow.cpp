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
#include <atomic>
#include <filesystem>
#include <memory>
#include <stdexcept>
#include <vector>

namespace Listi {
namespace {
constexpr uint32 kCheck = 'suck', kEdit = 'sued', kFind = 'sutl', kGet = 'sugt',
                 kProvider = 'supr', kSelected = 'susl', kSave = 'susv', kFinished = 'sufn';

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
    if (m->what != kCheck && m->what != kFind && m->what != kGet) {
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
        if (m->what == kFind) {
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

class Window : public BWindow {
public:
  explicit Window(Video selected)
      : BWindow(BRect(0, 0, 550, 330), "Download subtitles", B_TITLED_WINDOW,
                B_AUTO_UPDATE_SIZE_LIMITS | B_CLOSE_ON_ESCAPE), video(std::move(selected)) {
    auto layout = BLayoutBuilder::Group<>(this, B_VERTICAL, 6);
    layout.SetInsets(10);
    layout.Add(new WrappedLabel("subtitle video", ("Video: " + DisplayPathBytes(video.path)).c_str()));
    auto *sources = new BPopUpMenu("Subtitle source");
    for (const char *label : {"Wikimedia Commons", "Internet Archive"})
      sources->AddItem(new BMenuItem(label, new BMessage(kProvider)));
    sources->ItemAt(0)->SetMarked(true);
    source = new BMenuField("subtitle source", "Source:", sources);
    layout.Add(source);
    sources->SetTargetForItems(this);
    title = new BTextControl("subtitle title", "Commons file title:", "", nullptr);
    language = new BTextControl("subtitle language", "Language code:", "en", nullptr);
    for (auto *field : {title, language}) field->SetModificationMessage(new BMessage(kEdit));
    layout.Add(title).Add(language);
    find = new BButton("subtitle find", "Find Commons titles", new BMessage(kFind));
    fetch = new BButton("subtitle fetch", "Download", new BMessage(kGet));
    layout.AddGroup(B_HORIZONTAL, 6).Add(find).Add(fetch).AddGlue().End();
    titles = new BListView("subtitle matches", B_SINGLE_SELECTION_LIST);
    titles->SetSelectionMessage(new BMessage(kSelected));
    results = new BScrollView("subtitle results", titles, 0, false, true);
    results->SetExplicitMinSize(BSize(320, 72));
    layout.Add(results);
    results->Hide();
    destination = new WrappedLabel("subtitle destination", "");
    status = new WrappedLabel("subtitle status", "Checking the selected video…");
    save = new BButton("subtitle save", "Save subtitle", new BMessage(kSave));
    layout.Add(destination).Add(status).AddGroup(B_HORIZONTAL, 6).AddGlue()
        .Add(new BButton("subtitle close", "Close", new BMessage(B_QUIT_REQUESTED))).Add(save);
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
        auto *item = dynamic_cast<BStringItem *>(titles->ItemAt(titles->CurrentSelection()));
        if (!pending) {
          if (!archive && item) title->SetText(item->Text());
          if (item || archive) {
            ready.reset();
            status->SetMessage(Notice());
            Update();
          }
        }
        return;
      }
      case kFind: case kGet: Request(m->what); return;
      case kSave: Save(); return;
      default: BWindow::MessageReceived(m);
    }
  }

private:
  const char *Notice() const {
    return archive ? "Enter a public item ID, such as sintel_esp, then find its subtitle tracks." :
                     "Enter a public file title, such as Sintel movie 4K.webm, or search by prefix.";
  }
  void SourceControls() {
    title->SetLabel(archive ? "Archive item ID:" : "Commons file title:");
    title->SetToolTip(archive ? "Example: sintel_esp" : "Example: Sintel movie 4K.webm");
    find->SetLabel(archive ? "Find subtitle tracks" : "Find Commons titles");
    status->SetMessage(checked ? Notice() : "Checking the selected video…");
  }
  std::string SelectedTrack() const {
    if (!archive || listedTitle != title->Text() || listedLanguage != language->Text()) return {};
    auto *item = dynamic_cast<BStringItem *>(titles->ItemAt(titles->CurrentSelection()));
    return item ? item->Text() : "";
  }
  void ClearTitles() {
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
    find->SetEnabled(edit && valid && !inputTitle.empty());
    fetch->SetEnabled(find->IsEnabled() && (!archive || !SelectedTrack().empty()));
    save->SetEnabled(edit && ready && !ready->vtt.empty());
  }
  void Request(uint32 action) {
    if (!checked || pending || !(action == kFind ? find : fetch)->IsEnabled()) return;
    const auto track = SelectedTrack();
    if (action == kGet && archive && track.empty()) return;
    ready.reset();
    if (action == kFind) ClearTitles();
    BMessage request(action);
    request.AddBool("archive", archive);
    request.AddString("track", track.c_str());
    request.AddString("title", title->Text());
    request.AddString("language", language->Text());
    if (reader && reader->PostMessage(&request) == B_OK) {
      pending = true;
      status->SetMessage(action == kFind ? "Looking for matching subtitles…" : "Downloading timed text…");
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
    } else if (action == kFind) {
      listedTitle = output->title;
      listedLanguage = output->language;
      for (const auto &match : output->matches) {
        if (titles->CountItems() == 12) break;
        auto item = std::make_unique<BStringItem>(match.c_str());
        if (titles->AddItem(item.get())) item.release();
      }
      status->SetMessage(!titles->CountItems() ? "No matching subtitles in this language." :
          archive ? "Select a subtitle track, then choose Download." :
                    "Select a Commons title, then choose Download.");
    } else {
      ready = output;
      const auto &name = output->archive ? output->track : output->title;
      status->SetMessage(("Downloaded: " + DisplayPathBytes(name) + ". Choose Save subtitle to create the file shown above.").c_str());
    }
    Update();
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
  BButton *find, *fetch, *save;
  bool checked = false, pending = true, archive = false;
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
