// SPDX-License-Identifier: MIT
#include "FilmBrowser.h"
#include "ApplicationServices.h"
#include "BitmapMailbox.h"
#include "Common.h"
#include "FolderPlayer.h"
#include "MediaFilm.h"
#include "MediaTree.h"
#include "MessageStore.h"
#include "PaneModel.h"
#include "PluginLoader.h"
#include "ReadWorker.h"
#include <Alert.h>
#include <LayoutBuilder.h>
#include <ListView.h>
#include <MenuItem.h>
#include <PopUpMenu.h>
#include <ScrollView.h>
#include <StringItem.h>
#include <Window.h>
#include <algorithm>

#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "FilmBrowser"

namespace Listi {
namespace {
constexpr uint32 scan = 'fsc6', ready = 'frd6', toggle = 'ftg6', invoke = 'fin6';
struct FilmReader final : ReadWorker {
  BMessenger target;
  std::shared_ptr<std::atomic<int64>> generation;
  std::shared_ptr<BitmapMailbox> images;
  FilmReader(BHandler *view, decltype(generation) g, decltype(images) b)
      : ReadWorker("film reader"), target(view), generation(g), images(b) {}
  void MessageReceived(BMessage *m) override {
    if (m->what != scan) return BLooper::MessageReceived(m);
    const auto serial = m->GetInt64("serial", -1);
    TransferControl control;
    control.proceed = [&] { return generation->load() == serial; };
    try {
      control.Check();
      auto files = ListFiles(m->GetString("path", ""), control);
      std::sort(files.begin(), files.end(), [](const auto &a, const auto &b) {
        return a.directory != b.directory ? a.directory : a.name < b.name;
      });
      for (const auto &file : files) {
        control.Check();
        struct stat st{};
        if (lstat(file.path.c_str(), &st)) continue;
        auto kind = LocalMediaKind::Other;
        if (S_ISREG(st.st_mode)) {
          try { kind = ClassifyLocalMediaFile(file.path, st); }
          catch (const std::exception &) {}
        }
        control.Check();
        BMessage result(ready);
        result.AddInt64("serial", serial);
        result.AddString("path", file.path.c_str());
        result.AddString("name", file.name.c_str());
        result.AddBool("dir", S_ISDIR(st.st_mode));
        result.AddInt32("kind", int32(kind));
        result.AddData("stat", B_RAW_TYPE, &st, sizeof(st));
        if (m->GetInt32("mode", 0) == 3 && kind == LocalMediaKind::Video)
          result.AddInt64("image", images->Put(MediaFilm::Thumbnail(file.path, control).release()));
        control.Check();
        if (target.SendMessage(&result, (BHandler *)nullptr, 500000) != B_OK) return;
      }
      BMessage end(ready);
      end.AddInt64("serial", serial);
      end.AddBool("complete", true);
      target.SendMessage(&end, (BHandler *)nullptr, 500000);
    } catch (const Cancelled &) {
    } catch (const std::exception &) {
      BMessage error(ready);
      error.AddInt64("serial", serial);
      error.AddBool("failed", true);
      target.SendMessage(&error, (BHandler *)nullptr, 500000);
    }
  }
};

struct FilmItem : BStringItem {
  PaneEntry entry;
  std::unique_ptr<BBitmap> image;
  bool video;
  explicit FilmItem(BMessage &m) : BStringItem(m.GetString("name", "")),
      video(m.GetInt32("kind", -1) == int32(LocalMediaKind::Video)) {
    entry.name = Text();
    entry.path = m.GetString("path", "");
    entry.directory = m.GetBool("dir", false);
    const void *data;
    ssize_t size;
    struct stat st{};
    if (m.FindData("stat", B_RAW_TYPE, &data, &size) == B_OK && size == sizeof(st)) {
      memcpy(&st, data, size);
      entry.device = st.st_dev;
      entry.node = st.st_ino;
      entry.size = st.st_size;
      entry.modified = st.st_mtime;
      entry.modifiedKnown = true;
      entry.nativeModifiedNanos = st.st_mtim.tv_nsec;
      entry.nativeChanged = st.st_ctim.tv_sec;
      entry.nativeChangedNanos = st.st_ctim.tv_nsec;
      entry.permissions = st.st_mode;
    } else video = false;
  }
  void Update(BView *view, const BFont *font) override {
    BStringItem::Update(view, font);
    SetHeight(std::max(Height(), 66.f));
    SetWidth(Width() + 100);
  }
  void DrawItem(BView *view, BRect rect, bool) override {
    view->PushState();
    view->SetHighColor(ui_color(IsSelected() ? B_LIST_SELECTED_BACKGROUND_COLOR : B_LIST_BACKGROUND_COLOR));
    view->FillRect(rect);
    view->SetHighColor(ui_color(IsSelected() ? B_LIST_SELECTED_ITEM_TEXT_COLOR : B_LIST_ITEM_TEXT_COLOR));
    if (image) {
      auto bounds = image->Bounds();
      float scale = std::min(90.f / (bounds.Width()+1), 60.f / (bounds.Height()+1));
      view->DrawBitmap(image.get(), bounds, BRect(rect.left+3, rect.top+3,
          rect.left+3+scale*bounds.Width(), rect.top+3+scale*bounds.Height()));
    } else if (entry.directory) view->DrawString("▸", BPoint(rect.left+12, rect.top+36));
    view->SetDrawingMode(B_OP_OVER);
    view->DrawString(Text(), BPoint(rect.left+100, rect.top+36));
    view->PopState();
  }
};

class FilmList final : public BListView {
  MediaFilm film;
  ReadWorker *reader = nullptr;
  bool complete = false;
  std::shared_ptr<std::atomic<int64>> generation = std::make_shared<std::atomic<int64>>(0);
  std::shared_ptr<BitmapMailbox> images = std::make_shared<BitmapMailbox>(128);
public:
  std::string path;
  FilmList() : BListView("film list") {}
  bool Complete() const { return complete; }
  void Toggle() {
    film.Toggle();
    Reset();
  }
  void Reset() {
    ++*generation;
    complete = false;
    images->Clear();
    while (CountItems()) delete RemoveItem(CountItems()-1);
    if (!Window()) return;
    SetInvocationMessage(new BMessage(invoke));
    InvocationMessage()->AddInt64("serial", generation->load());
    if (!reader) {
      reader = new FilmReader(this, generation, images);
      StartReadWorker(reader);
    }
    BMessage job(scan);
    job.AddInt32("mode", MediaFilm::Mode());
    job.AddString("path", path.c_str());
    job.AddInt64("serial", generation->load());
    if (!reader || reader->PostMessage(&job) != B_OK) Fail();
  }
  void Fail() {
    auto error = new BStringItem(B_TRANSLATE("Could not read folder"));
    error->SetEnabled(false);
    AddItem(error);
  }
  void DetachedFromWindow() override {
    ++*generation;
    RetireReadWorker(reader);
    BListView::DetachedFromWindow();
  }
  ~FilmList() override {
    while (CountItems()) delete RemoveItem(CountItems()-1);
  }
  void MouseDown(BPoint point) override {
    if (!(Window()->CurrentMessage()->GetInt32("buttons", 0) & B_SECONDARY_MOUSE_BUTTON))
      return BListView::MouseDown(point);
    BPopUpMenu menu("film");
    menu.AddItem(film.MenuItem(new BMessage(toggle)));
    if (menu.Go(ConvertToScreen(point), false, true)) {
      Toggle();
    }
  }
  bool Current(BMessage &m) const { return m.GetInt64("serial", -1) == generation->load(); }
  void MessageReceived(BMessage *m) override {
    if (m->what != ready) return BListView::MessageReceived(m);
    auto bitmap = images->Take(m->GetInt64("image", -1));
    if (!Current(*m)) return;
    if (m->GetBool("complete", false)) { complete = true; return; }
    if (m->GetBool("failed", false)) return Fail();
    if (!film.Visible(m->GetBool("dir", false), LocalMediaKind(m->GetInt32("kind", 0)))) return;
    auto row = new FilmItem(*m);
    row->image = std::move(bitmap);
    if (!AddItem(row)) delete row;
  }
};

class FilmWindow final : public BWindow {
  FilmList *list = new FilmList;
  MediaTree *tree;
  BGroupView *player = CreateFolderPlayer();
  std::string settings;
public:
  FilmWindow(const std::string &folder, int side)
      : BWindow(BRect(80,80,800,540), B_TRANSLATE("Film"), B_TITLED_WINDOW,
          B_AUTO_UPDATE_SIZE_LIMITS), settings(SettingsPath(side ? "FilmRight" : "FilmLeft").String()) {
    tree = new MediaTree(this, new BScrollView("film scroll", list, 0, false, true));
    BLayoutBuilder::Group<>(this, B_VERTICAL, 0).Add(tree).Add(player, 0);
    try { tree->Restore(LoadMessageStore(settings, true)); }
    catch (const std::exception &) {}
    list->SetTarget(this);
    Navigate(folder);
  }
  void Navigate(const std::string &folder) {
    if (folder.empty() || folder.front() != '/') return;
    list->path = folder;
    tree->ShowPath(folder);
    list->Reset();
  }
  void WindowActivated(bool active) override {
    BWindow::WindowActivated(active);
    if (active) tree->ShowPath(list->path);
  }
  bool QuitRequested() override {
    BMessage saved;
    tree->Save(saved);
    try { SaveMessageStore(settings, saved); }
    catch (const std::exception &) { fprintf(stderr, "Film tree settings not saved\n"); }
    StopFolderPlayback(player);
    return true;
  }
  void MessageReceived(BMessage *m) override {
    if (m->what == kNavigate) return Navigate(m->GetString("path", ""));
    if (m->what != invoke) return BWindow::MessageReceived(m);
    if (!list->Current(*m)) return;
    auto item = dynamic_cast<FilmItem *>(list->ItemAt(m->GetInt32("index", -1)));
    if (!item) return;
    if (item->entry.directory) return Navigate(item->entry.path);
    if (!item->video) return;
    if (!PlaybackAvailable()) {
      auto issue = PluginIssue(Capability::Media);
      if (issue.empty()) issue = B_TRANSLATE("Enable embedded playback to play a film.");
      (new BAlert("Film playback", issue.c_str(), B_TRANSLATE("Close")))->Go(nullptr);
      return;
    }
    std::vector<PaneEntry *> rows;
    for (int i = 0; i < list->CountItems(); ++i) {
      auto row = dynamic_cast<FilmItem *>(list->ItemAt(i));
      if (row && row->video) rows.push_back(&row->entry);
    }
    PlayFolder(player, list->path, rows, item->entry.path);
  }
};
}
void OpenFilmBrowser(const std::string &path, int side) {
  (new FilmWindow(path, side))->Show();
}
}
