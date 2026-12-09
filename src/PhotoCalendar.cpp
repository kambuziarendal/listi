// SPDX-License-Identifier: MIT
#include "PhotoCalendar.h"
#include "AdaptiveScrollView.h"
#include "DisplayPathBytes.h"
#include "ImagePreview.h"
#include "ReadWorker.h"
#include <LayoutBuilder.h>
#include <ListView.h>
#include <MenuField.h>
#include <MenuItem.h>
#include <PopUpMenu.h>
#include <ScrollView.h>
#include <StringItem.h>
#include <StringView.h>
#include <TranslatorRoster.h>
#include <TranslatorFormats.h>
#include <Window.h>
#include <chrono>
#include <filesystem>
#include <future>
#include <map>
#include <Catalog.h>

#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "PhotoCalendar"


namespace Listi {
namespace {
constexpr uint32 kScan = 'pcsc', kReady = 'pcrd', kPeriod = 'pcpr',
                 kGroup = 'pcgr', kSelect = 'pcsl';
struct Index {
  std::map<std::string, std::string> datesByPath;
  std::string notice;
};
class Scanner : public ReadWorker {
  const std::filesystem::path folder;
  const bool includeSubfolders;
  BMessenger target;
  std::promise<Index> result;
  std::shared_ptr<std::atomic_bool> closed;
public:
  Scanner(std::string path, bool recursive, BMessenger window, std::promise<Index> reply,
          std::shared_ptr<std::atomic_bool> stop)
      : ReadWorker("Photo calendar reader"), folder(std::move(path)),
        includeSubfolders(recursive), target(window),
        result(std::move(reply)), closed(std::move(stop)) {}
  void MessageReceived(BMessage *msg) override {
    if (msg->what != kScan) { ReadWorker::MessageReceived(msg); return; }
    Index index;
    try {
      auto *roster = BTranslatorRoster::Default();
      if (!roster) throw std::runtime_error("Image translators unavailable.");
      auto scan = [&](auto entries) {
        for (const auto &entry : entries) {
          if (closed->load()) return;
          if (!std::filesystem::is_regular_file(entry.symlink_status())) continue;
          try {
            Inspector::Input file(entry.path().string());
            translator_info info{};
            if (roster->Identify(&file, nullptr, &info, 0, nullptr, B_TRANSLATOR_BITMAP) != B_OK ||
                info.group != B_TRANSLATOR_BITMAP) continue;
            const auto photo = Inspector::ReadPhotoInfo([&](size_t pos, void *out, size_t size) {
              return file.ReadAt(pos, out, size) == ssize_t(size);
            });
            const auto relativePath = entry.path().lexically_relative(folder);
            index.datesByPath.emplace(relativePath.string(), photo.captureDate);
          } catch (const std::runtime_error &) {
            index.notice = "Some files could not be read.";
          }
        }
      };
      if (includeSubfolders)
        scan(std::filesystem::recursive_directory_iterator(folder));
      else
        scan(std::filesystem::directory_iterator(folder));
    } catch (const std::filesystem::filesystem_error &e) {
      index.notice = includeSubfolders ? "Scan incomplete: could not read all folders." : e.what();
    } catch (const std::exception &e) { index.notice = e.what(); }
    if (closed->load()) return;
    result.set_value(std::move(index));
    target.SendMessage(kReady);
  }
};
class Calendar : public BWindow {
  const std::filesystem::path folder;
  BListView *dates, *files;
  BScrollView *filesScroll;
  ImagePreview *preview;
  BStringView *status;
  ReadWorker *reader = nullptr;
  std::shared_ptr<std::atomic_bool> closed = std::make_shared<std::atomic_bool>(false);
  std::future<Index> pending;
  Index index;
  size_t prefix = 10;
  std::map<std::string, std::vector<std::string>> groups;
  const std::vector<std::string> *current = nullptr;
  static void Clear(BListView *list) {
    while (list->CountItems()) delete list->RemoveItem(list->CountItems()-1);
  }
  void Group() {
    const int32 selected = dates->CurrentSelection();
    current = nullptr;
    Clear(files);
    if (selected >= 0) {
      auto *item = static_cast<BStringItem *>(dates->ItemAt(selected));
      current = &groups.at(item->Text());
      for (const auto &file : *current)
        files->AddItem(new BStringItem(DisplayPathBytes(file).c_str()));
      files->Select(0);
    }
    filesScroll->InvalidateLayout();
    ShowPhoto();
  }
  void ShowPhoto() {
    const auto row = files->CurrentSelection();
    preview->ShowFile(current && row >= 0 && size_t(row) < current->size()
        ? (folder / current->at(row)).string() : "");
  }
  void Regroup() {
    current = nullptr;
    groups.clear();
    for (const auto &[path, date] : index.datesByPath)
      groups[date.empty() ? "Unknown" : date.substr(0, prefix)].push_back(path);
    Clear(dates);
    for (const auto &[key, members] : groups) dates->AddItem(new BStringItem(key.c_str()));
    if (!groups.empty()) dates->Select(0);
    Group();
  }
public:
  Calendar(BWindow *owner, const std::string &path, bool includeSubfolders)
      : BWindow(BRect(0,0,750,430), includeSubfolders
                    ? "Photo calendar including subfolders" : "Photo calendar", B_TITLED_WINDOW,
                B_AUTO_UPDATE_SIZE_LIMITS | B_CLOSE_ON_ESCAPE), folder(path) {
    auto menu = new BPopUpMenu("Calendar period");
    const std::pair<const char *, int32> periods[] = {{"Day", 10}, {"Month", 7}, {"Year", 4}};
    for (const auto &[label, length] : periods) {
      auto msg = new BMessage(kPeriod);
      msg->AddInt32("length", length);
      menu->AddItem(new BMenuItem(label, msg));
    }
    menu->ItemAt(0)->SetMarked(true);
    menu->SetTargetForItems(this);
    dates = new BListView("capture dates");
    files = new BListView("calendar images");
    dates->SetSelectionMessage(new BMessage(kGroup));
    files->SetSelectionMessage(new BMessage(kSelect));
    preview = new ImagePreview(true);
    auto datesScroll = new BScrollView("date list", dates, 0, false, true);
    if (includeSubfolders)
      filesScroll = new AdaptiveScrollView("image list", files, true);
    else
      filesScroll = new BScrollView("image list", files, 0, false, true);
    datesScroll->SetExplicitMinSize(BSize(105,100));
    filesScroll->SetExplicitMinSize(BSize(115,100));
    status = new BStringView("calendar status", B_TRANSLATE("Reading image dates…"));
    BLayoutBuilder::Group<>(this, B_VERTICAL, 6).SetInsets(8)
      .AddGroup(B_HORIZONTAL, 8)
        .Add(new BMenuField("calendar period", B_TRANSLATE("Group by:"), menu)).AddGlue().Add(status).End()
      .AddGroup(B_HORIZONTAL, 6).Add(datesScroll, 1).Add(filesScroll, 2).Add(preview, 4).End();
    dates->SetTarget(this);
    files->SetTarget(this);
    CenterIn(owner->Frame());
    MoveOnScreen();
    std::promise<Index> result;
    pending = result.get_future();
    reader = new Scanner(path, includeSubfolders, BMessenger(this), std::move(result), closed);
    if (!StartReadWorker(reader) || reader->PostMessage(kScan) != B_OK)
      status->SetText(B_TRANSLATE("Cannot start photo calendar reader."));
  }
  ~Calendar() override { closed->store(true); RetireReadWorker(reader); }
  void MessageReceived(BMessage *msg) override {
    switch (msg->what) {
    case kReady:
      if (!pending.valid() || pending.wait_for(std::chrono::seconds(0)) != std::future_status::ready) break;
      index = pending.get();
      RetireReadWorker(reader);
      status->SetText(index.notice.empty()
          ? (std::to_string(index.datesByPath.size()) + (index.datesByPath.size() == 1 ? " image" : " images")).c_str() : index.notice.c_str());
      Regroup();
      break;
    case kPeriod: {
      const size_t length = msg->GetInt32("length", 10);
      if (length != prefix) {
        prefix = length;
        Regroup();
      }
      break;
    }
    case kGroup: Group(); break;
    case kSelect: ShowPhoto(); break;
    default: BWindow::MessageReceived(msg);
    }
  }
};
}
void OpenPhotoCalendar(BWindow *owner, const std::string &folder, bool includeSubfolders) {
  (new Calendar(owner, folder, includeSubfolders))->Show();
}
}
