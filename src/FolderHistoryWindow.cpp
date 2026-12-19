// SPDX-License-Identifier: MIT
#include "FolderHistory.h"
#include "ByteDifference.h"
#include "DisplayPathBytes.h"
#include "LeafName.h"
#include "InspectorContent.h"
#include "InspectorPhoto.h"
#include "VirtualFile.h"
#include <Bitmap.h>
#include "HistorySettings.h"
#include "AutomaticHistory.h"
#include "FolderHistoryListing.h"
#include "PanelTools.h"
#include "ViewVisibility.h"

#include <Alert.h>
#include <Button.h>
#include <Catalog.h>
#include <Entry.h>
#include <FilePanel.h>
#include <GroupView.h>
#include <LayoutBuilder.h>
#include <ListView.h>
#include <Messenger.h>
#include <Path.h>
#include <ScrollView.h>
#include <Screen.h>
#include <Slider.h>
#include <String.h>
#include <StringView.h>
#include <TextControl.h>
#include <TextView.h>
#include <Window.h>
#include <algorithm>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <map>
#include <mutex>
#include <stdexcept>
#include <sys/stat.h>
#include <thread>
#include <vector>
#include <unistd.h>

#define B_TRANSLATION_CONTEXT "Folder history"

namespace Listi {
namespace {
namespace fs = std::filesystem;
constexpr uint32 kOpen = 'fbop', kChoose = 'fbch', kChosen = 'fbcn', kSave = 'fbsv',
    kCompareBytes = 'fbby', kCompare = 'fbcm', kLoad = 'fbld', kOlder = 'fbol', kNewer = 'fbnw', kSelect = 'fbse',
    kPickFile = 'fbpf', kPickFolder = 'fbpd', kRestore = 'fbrs', kDone = 'fbdn',
    kNextChange = 'fbnc', kProtect = 'fbpt', kUnprotect = 'fbup', kClean = 'fbcl',
    kCancel = 'fbca', kRefresh = 'fbrf', kSuggest = 'fbsu', kConfirm = 'fbcf', kBack = 'fbbk';
std::atomic_int active{0};

std::string PointDate(const std::string &id) {
  time_t seconds = std::strtoll(id.c_str() + 6, nullptr, 10) / 1000000;
  tm local{};
  char text[64];
  if (localtime_r(&seconds, &local) && strftime(text, sizeof(text), "%Y-%m-%d %H:%M:%S", &local))
    return text;
  return "Unknown date";
}

// A suggestion is not a reservation. Restore still creates the result exclusively.
std::string SuggestCopy(const fs::path &parent, const fs::path &base, bool folder) {
  const long reported = pathconf(parent.c_str(), _PC_NAME_MAX);
  const size_t limit = reported > 0 ? std::min<long>(reported, B_FILE_NAME_LENGTH - 1)
                                    : B_FILE_NAME_LENGTH - 1;
  const auto extension = folder ? std::string() : base.extension().string();
  for (unsigned i = 1; i <= 1000; ++i) {
    std::string suffix = folder ? " restored" : "";
    if (i > 1)
      suffix += " (" + std::to_string(i) + ")";
    const auto name = !extension.empty() && suffix.size() + extension.size() < limit
        ? SuffixedLeafName(base.stem().string(), suffix + extension, limit)
        : SuffixedLeafName(base.string(), suffix, limit);
    auto path = parent / name;
    if (!fs::exists(fs::symlink_status(path))) return path.string();
  }
  throw std::runtime_error("Choose another containing folder: no unused copy name was found.");
}

class Timeline : public BSlider {
public:
  Timeline() : BSlider("version timeline", "Saved version", new BMessage(kLoad),
                       0, 1, B_HORIZONTAL) {
    SetModificationMessage(new BMessage(kLoad));
    SetToolTip(B_TRANSLATE("Slide or scroll to browse saved versions"));
  }
  void MessageReceived(BMessage *m) override {
    if (m->what == B_MOUSE_WHEEL_CHANGED && IsEnabled()) {
      float delta = m->GetFloat("be:wheel_delta_y", 0);
      if (delta != 0) {
        SetValue(Value() + (delta > 0 ? -1 : 1));
        Invoke();
      }
      return;
    }
    BSlider::MessageReceived(m);
  }
};

struct ComparisonSide {
  std::string text, error;
  std::unique_ptr<BBitmap> image;
};

template<class Reader>
ComparisonSide ReadComparison(Reader read, const std::atomic_bool &cancel) {
  try {
    auto bytes = read();
    TransferControl control;
    control.proceed = [&] { return !cancel.load(); };
    if (auto image = Inspector::DecodeComparisonImage(bytes, control))
      return {{}, {}, std::move(image)};
    if (bytes.size() > Inspector::TextLimit)
      throw std::runtime_error("File exceeds the comparison limit for text (256 KiB).");
    Inspector::ValidateText(bytes);
    Inspector::NormalizeNewlines(bytes);
    return {std::move(bytes), {}, {}};
  } catch (const std::exception &error) {
    return {{}, error.what(), {}};
  }
}

class ComparisonImageView : public BView {
  std::unique_ptr<BBitmap> image;
public:
  ComparisonImageView(const char *name, std::unique_ptr<BBitmap> bitmap)
      : BView(name, B_WILL_DRAW | B_SUPPORTS_LAYOUT | B_FULL_UPDATE_ON_RESIZE),
        image(std::move(bitmap)) {
    SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
    SetExplicitMinSize(BSize(80, 60));
  }
  void Draw(BRect) override {
    const BRect src = image->Bounds(), area = Bounds();
    const auto fit = Inspector::PhotoView{}.Region(src.Width() + 1, src.Height() + 1,
                                                  area.Width() + 1, area.Height() + 1);
    if (fit.scale <= 0) return;
    BRect dst(fit.x, fit.y, fit.x + fit.width * fit.scale - 1,
              fit.y + fit.height * fit.scale - 1);
    SetDrawingMode(image->ColorSpace() == B_RGBA32 ? B_OP_ALPHA : B_OP_COPY);
    DrawBitmap(image.get(), src, dst);
  }
};

// Both sides have already been validated and normalized by ReadComparison.
std::string HistoryTextSummary(const ComparisonSide &saved, const ComparisonSide &current) {
  if (saved.image || current.image || !saved.error.empty() || !current.error.empty())
    return {};
  const auto difference = std::mismatch(saved.text.begin(), saved.text.end(),
                                        current.text.begin(), current.text.end());
  if (difference.first == saved.text.end() && difference.second == current.text.end())
    return B_TRANSLATE("Displayed text matches after newline normalization.");
  const auto line = 1 + std::count(saved.text.begin(), difference.first, '\n');
  BString message(B_TRANSLATE("First difference in displayed text: line %line%."));
  message.ReplaceFirst("%line%", std::to_string(line).c_str());
  return message.String();
}

void ShowComparison(const std::string &file, const std::string &point,
                    ComparisonSide &saved, ComparisonSide &current) {
  auto *window = new BWindow(BRect(120, 100, 880, 520), "Compare with current",
                             B_TITLED_WINDOW, B_AUTO_UPDATE_SIZE_LIMITS);
  auto layout = BLayoutBuilder::Group<>(window, B_VERTICAL);
  layout.SetInsets(B_USE_SMALL_SPACING);
  auto *path = new BStringView("comparison path", file.c_str());
  path->SetTruncation(B_TRUNCATE_MIDDLE);
  path->SetExplicitMinSize(BSize(80, B_SIZE_UNSET));
  path->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));
  path->SetToolTip(file.c_str());
  layout.Add(path);
  const auto summary = HistoryTextSummary(saved, current);
  if (!summary.empty())
    layout.Add(new BStringView("history text comparison", summary.c_str()));
  auto columns = layout.AddGroup(B_HORIZONTAL);
  auto add = [&](const char *name, std::string label, ComparisonSide &side) {
    if (!side.error.empty()) label += " (unavailable)";
    else if (side.image) {
      const auto bounds = side.image->Bounds();
      label += " (" + std::to_string(bounds.IntegerWidth() + 1) + " × " +
               std::to_string(bounds.IntegerHeight() + 1) + " px)";
    } else if (side.text.empty()) label += " (empty file)";
    auto *heading = new BStringView(nullptr, label.c_str());
    heading->SetTruncation(B_TRUNCATE_END);
    heading->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));
    heading->SetToolTip(label.c_str());
    auto column = columns.AddGroup(B_VERTICAL, B_USE_SMALL_SPACING, 1);
    column.Add(heading);
    if (side.image) {
      column.Add(new ComparisonImageView((std::string(name) + " image").c_str(), std::move(side.image)));
      return;
    }
    auto *text = new BTextView((std::string(name) + " text").c_str());
    text->MakeEditable(false);
    text->SetText(side.error.empty() ? side.text.c_str() : side.error.c_str());
    auto *scroll = new BScrollView(nullptr, text, 0, false, true);
    column.Add(scroll);
  };
  add("saved", "Saved: " + PointDate(point), saved);
  add("current", "Current", current);
  window->AddShortcut('W', B_COMMAND_KEY, new BMessage(B_QUIT_REQUESTED));
  window->ResizeTo(std::min(760.f, BScreen(window).Frame().Width() - 32),
                   std::min(420.f, BScreen(window).Frame().Height() - 56));
  window->MoveOnScreen();
  window->Show();
}

struct Task {
  std::atomic_bool cancel{false};
  std::mutex lock;
  std::shared_ptr<HistoryStore> store;
  BMessage snapshot;
  HistoryRows rows;
  ComparisonSide saved, current;
  std::string notice, suggestion, file;
  bool manual = false, failed = false;
};

class HistoryView : public BGroupView {
public:
  HistoryView(const char *path, int32 side, bool savedOnly = false)
      : BGroupView(B_VERTICAL), source(path), panel(side), savedOnly(savedOnly) {
    SetName("folder history browser");
    header = new BStringView("history source",
        savedOnly ? "Saved folder history (read-only)" : ("History: " + source).c_str());
    header->SetTruncation(B_TRUNCATE_MIDDLE);
    header->SetToolTip(source.c_str());
    auto controls = BLayoutBuilder::Group<>(this, B_VERTICAL, B_USE_SMALL_SPACING);
    controls.SetInsets(B_USE_SMALL_SPACING);
    auto top = controls.AddGroup(B_HORIZONTAL);
    top.Add(header).AddGlue();
    refresh = Button("Refresh", kRefresh);
    top.Add(refresh);
    if (panel >= 0) {
      auto *message = new BMessage(kClosePanelPage);
      message->AddInt32("pane", panel);
      message->AddInt32("closingPage", int32(PanelPage::History));
      close = new BButton("close history", "×", message);
      close->SetToolTip(B_TRANSLATE("Close history and return to this panel’s files"));
      top.Add(close);
    }
    top.End();
    choose = Button("Choose history folder…", kChoose);
    controls.Add(choose, 0);
    timeline = new Timeline();
    older = Button("‹", kOlder);
    newer = Button("›", kNewer);
    older->SetToolTip(B_TRANSLATE("Previous saved version"));
    newer->SetToolTip(B_TRANSLATE("Next saved version"));
    nextChange = Button("Next changed entry", kNextChange);
    controls.AddGroup(B_HORIZONTAL).Add(older).Add(timeline).Add(newer).Add(nextChange).End();
    list = new BListView("saved files");
    list->SetSelectionMessage(new BMessage(kSelect));
    controls.Add(new BScrollView("saved files scroll", list, 0, false, true));
    notice = new BStringView("history status",
        savedOnly ? "Choose the folder where versions are stored." : "Looking for saved versions…");
    notice->SetTruncation(B_TRUNCATE_END);
    controls.Add(notice);
    if (panel < 0) {
      if (!savedOnly) {
        save = Button("Save version", kSave);
        compare = Button("Compare with current", kCompare);
        compareBytes = Button("Compare bytes with current…", kCompareBytes);
        protect = Button("Protect version", kProtect);
        cleanup = Button("Clean up versions…", kClean);
        controls.AddGroup(B_HORIZONTAL).Add(protect).Add(cleanup).AddGlue().End();
      }
      one = Button("Restore file…", kPickFile);
      all = Button("Restore folder…", kPickFolder);
      cancel = Button("Cancel", kCancel);
      confirmRow = new BGroupView(B_VERTICAL);
      copyPath = new BTextControl("restore path", "New copy:", "", nullptr);
      confirm = Button("Restore copy", kConfirm);
      back = Button("Cancel", kBack);
      BLayoutBuilder::Group<>(confirmRow, B_VERTICAL, B_USE_SMALL_SPACING).Add(copyPath)
          .AddGroup(B_HORIZONTAL).AddGlue().Add(back).Add(confirm).End();
      controls.Add(confirmRow, 0);
      SetViewVisible(confirmRow, false);
      actions = new BGroupView(B_HORIZONTAL);
      auto buttons = BLayoutBuilder::Group<>(actions, B_HORIZONTAL);
      if (save) buttons.Add(save).Add(compare).Add(compareBytes);
      buttons.Add(cancel).AddGlue().Add(one).Add(all);
      controls.Add(actions, 0);
    }
    SetViewVisible(choose, savedOnly);
    if (close) close->SetFlat(true);
    Update();
  }

  ~HistoryView() override {
    if (task) task->cancel = true;
    Clear();
  }

  bool Writing() const { return task && (kind == kRestore || kind == kSave || kind == kProtect || kind == kUnprotect || kind == kClean); }

  void AttachedToWindow() override {
    BGroupView::AttachedToWindow();
    for (auto *button : {older, newer, nextChange, choose, refresh, save, compare, compareBytes, protect, cleanup, cancel, one, all, confirm, back})
      if (button) button->SetTarget(this);
    list->SetTarget(this);
    timeline->SetTarget(this);
    if (close) BindPanelClose(*close, *this);
    if (savedOnly) Window()->PostMessage(kChoose, this);
    else Start(kOpen);
  }

  void MessageReceived(BMessage *m) override {
    switch (m->what) {
    case kRefresh: Start(store ? kRefresh : kOpen); break;
    case kChoose:
      if (configuredUnavailable) {
        if (LaunchHistoryHelper(true) != B_OK) Status("Could not open automatic history settings.");
      } else Pick(false, {});
      break;
    case kChosen: {
      entry_ref ref;
      BPath path;
      if (!task && m->FindRef("refs", &ref) == B_OK &&
          BEntry(&ref, true).GetPath(&path) == B_OK)
        Start(kOpen, path.Path());
      break;
    }
    case kNextChange:
      if (nextChange->IsEnabled() && !task && pendingPoint.empty() && !loaded.empty() && loaded == Wanted()) {
        size_t index = size_t(list->CurrentSelection() + 1);
        for (size_t remaining = rows.size(); remaining > 0; --remaining) {
          if (index >= rows.size()) index = 0;
          if (!rows[index].change.empty()) {
            list->Select(index);
            list->ScrollToSelection();
            break;
          }
          ++index;
        }
      }
      break;
    case kSave: Start(kSave); break;
    case kProtect:
      if (protect && protect->IsEnabled() && loaded == Wanted())
        Start(IsProtected() ? kUnprotect : kProtect);
      break;
    case kClean:
      if (cleanup && cleanup->IsEnabled()) {
        std::string question = "Remove " + std::to_string(removable) +
            " older unprotected version(s)? The newest and protected versions stay. "
            "Stored content objects are retained; this is not disk-space cleanup.";
        auto *alert = new BAlert("Clean up versions", question.c_str(), "Cancel", "Remove versions",
                                 nullptr, B_WIDTH_AS_USUAL, B_WARNING_ALERT);
        alert->SetShortcut(0, B_ESCAPE);
        alert->SetDefaultButton(alert->ButtonAt(0));
        if (alert->Go() == 1) Start(kClean);
      }
      break;
    case kCompareBytes:
    case kCompare:
      if (compare && !task && !loaded.empty() && loaded == Wanted() && SelectedFile())
        Start(m->what, {}, SelectedFile()->path);
      break;
    case kCancel:
      if (task) {
        task->cancel = true;
        cancel->SetEnabled(false);
        Status("Cancel requested…");
      }
      break;
    case kOlder: case kNewer:
      timeline->SetValue(timeline->Value() + (m->what == kOlder ? -1 : 1));
      // fall through
    case kLoad:
      EndConfirmation();
      if (!task && Wanted() != loaded)
        Start(kLoad);
      Update();
      break;
    case kSelect: Update(); break;
    case kPickFile: case kPickFolder:
      if (store && !task && !loaded.empty() && loaded == Wanted() &&
          (m->what == kPickFolder || SelectedFile()))
        Pick(true, m->what == kPickFolder ? "" : SelectedFile()->path);
      break;
    case kSuggest: {
      entry_ref ref;
      BPath path;
      if (!task && m->FindRef("refs", &ref) == B_OK &&
          BEntry(&ref, true).GetPath(&path) == B_OK) {
        auto version = std::string(m->GetString("point", ""));
        if (version != loaded || version != Wanted()) {
          Status("The version changed. Choose Restore again.");
          break;
        }
        Start(kSuggest, path.Path(), m->GetString("file", ""));
      }
      break;
    }
    case kConfirm:
      if (!task && !pendingPoint.empty() && loaded == pendingPoint && loaded == Wanted()) {
        std::string destination = copyPath->Text();
        auto file = pendingFile;
        EndConfirmation();
        Start(kRestore, destination, file);
      }
      break;
    case kBack: EndConfirmation(); Status("Restore canceled."); Update(); break;
    case kDone:
      Finish();
      break;
    default: BGroupView::MessageReceived(m);
    }
  }

private:
  BButton *Button(const char *label, uint32 what) {
    return new BButton(label, label, new BMessage(what));
  }
  void Status(const std::string &text) {
    notice->SetText(text.c_str());
    notice->SetToolTip(text.c_str());
  }
  std::string Wanted() const {
    const auto i = timeline->Value();
    return i >= 0 && size_t(i) < points.size() ? points[i] : "";
  }
  const HistoryRow *SelectedFile() const {
    auto i = list->CurrentSelection();
    return i >= 0 && size_t(i) < rows.size() && S_ISREG(rows[i].mode) ? &rows[i] : nullptr;
  }
  bool IsProtected() const {
    return !Wanted().empty() &&
        snapshot.GetBool("protected", int32(points.size()) - 1 - timeline->Value(), false);
  }
  void Clear() {
    while (list->CountItems()) delete list->RemoveItem(list->CountItems() - 1);
    rows.clear();
    loaded.clear();
  }
  void Update() {
    const bool browse = !task || kind == kLoad;
    const auto i = timeline->Value();
    const auto id = Wanted();
    // The slider value may already have changed when another control notifies
    // us, before the queued kLoad. Never relabel another version's rows.
    if (!loaded.empty() && loaded != id)
      Clear();
    std::string label = id.empty() ? "Saved versions" : PointDate(id) + "  (" +
        std::to_string(i + 1) + "/" + std::to_string(points.size()) + ")";
    if (IsProtected()) label += " · Protected";
    timeline->SetLabel(label.c_str());
    timeline->SetEnabled(browse && points.size() > 1);
    nextChange->SetEnabled(!task && pendingPoint.empty() && !loaded.empty() && loaded == id &&
        std::any_of(rows.begin(), rows.end(), [](const HistoryRow &row) { return !row.change.empty(); }));
    older->SetEnabled(browse && i > 0);
    newer->SetEnabled(browse && size_t(i + 1) < points.size());
    refresh->SetEnabled(!task && (!savedOnly || bool(store)));
    choose->SetEnabled(!task);
    if (actions) {
      SetViewVisible(actions, pendingPoint.empty());
      if (save) save->SetEnabled(!task && bool(store));
      if (protect) {
        protect->SetLabel(IsProtected() ? "Unprotect version" : "Protect version");
        protect->SetEnabled(!task && pendingPoint.empty() && !loaded.empty() && loaded == id);
        cleanup->SetEnabled(!task && pendingPoint.empty() && removable > 0);
      }
      SetViewVisible(cancel, task && (kind == kRestore || kind == kSave));
      cancel->SetEnabled(task && !task->cancel);
      all->SetEnabled(!task && !loaded.empty() && loaded == id);
      one->SetEnabled(all->IsEnabled() && SelectedFile());
      if (compare) compare->SetEnabled(one->IsEnabled());
      if (compareBytes) compareBytes->SetEnabled(one->IsEnabled());
    }
  }
  void Pick(bool restore, const std::string &file) {
    BMessenger target(this);
    BMessage selected(restore ? kSuggest : kChosen);
    selected.AddString("point", loaded.c_str());
    selected.AddString("file", file.c_str());
    picker = std::make_unique<BFilePanel>(B_OPEN_PANEL,
        &target, nullptr, B_DIRECTORY_NODE, false, &selected);
    picker->SetButtonLabel(B_DEFAULT_BUTTON, restore ? "Choose destination folder" : "Choose history folder");
    picker->Show();
  }

  void EndConfirmation() {
    pendingPoint.clear();
    pendingFile.clear();
    if (confirmRow) SetViewVisible(confirmRow, false);
  }

  void Start(uint32 action, std::string path = {}, std::string file = {}) {
    if (task || (action != kOpen && !store) || (savedOnly && action == kSave)) return;
    auto id = Wanted();
    if (action == kLoad && id.empty()) return;
    auto work = std::make_shared<Task>();
    if (action == kClean) work->snapshot = snapshot;
    if (active.fetch_add(1) >= 8) {
      --active;
      Status("History readers are busy. Try Refresh shortly.");
      return;
    }
    EndConfirmation();
    kind = action;
    loading = id;
    task = std::move(work);
    Status(action == kRestore ? "Restoring copy…" : action == kSave ? "Saving version…" : "Reading history…");
    Update();
    auto previous = timeline->Value() > 0 && !id.empty() ? points[timeline->Value() - 1] : "";
    try {
      std::thread([action, id, previous, path, file, source = source, savedOnly = savedOnly, existing = store,
                   work = task, reply = BMessenger(this)] {
        {
          const std::lock_guard<std::mutex> guard(work->lock);
          try {
            auto history = existing;
            if (action == kOpen && savedOnly) {
              history = std::make_shared<HistoryStore>(path);
            } else if (action == kOpen) {
              auto pair = HistoryPairFor(ReadHistorySettings(), source);
              auto destination = path.empty() ? pair.GetString("path", 1, "") : path;
              if (destination.empty()) {
                work->manual = true;
                throw std::runtime_error("Choose the folder where versions are stored.");
              }
              try {
                history = std::make_shared<HistoryStore>(source, destination);
              } catch (const fs::filesystem_error &) {
                throw std::runtime_error("History folder is unavailable. Check that it is connected: " + destination);
              }
              if (pair.HasString("path") && !history->FolderIdentity().HasSameData(pair))
                throw std::runtime_error("Configured folders changed. Check automatic history settings.");
            }
            if (action == kOpen || action == kRefresh || action == kSave || action == kProtect ||
                action == kUnprotect || action == kClean) {
              if (action == kSave) history->Save(work->cancel);
              if (action == kProtect || action == kUnprotect)
                history->SetProtected(id, action == kProtect);
              if (action == kClean)
                work->notice = "Removed " + std::to_string(history->CleanUp(work->snapshot)) + " saved version(s).";
              work->snapshot = history->Points();
              work->store = std::move(history);
            } else if (action == kLoad) {
              work->rows = DescribeVersion(*history, id, previous, work->notice, work->cancel);
            } else if (action == kCompareBytes) {
              const auto saved = history->ReadSavedFile(id, file, Inspector::TextLimit);
              const auto current = history->ReadCurrentFile(file, Inspector::TextLimit);
              work->notice = DisplayPathBytes(file) + "\nLeft: saved version. Right: current file.\n" +
                  InspectBytes(saved, current);
            } else if (action == kCompare) {
              work->file = (fs::path(history->SourcePath()) / file).string();
              work->saved = ReadComparison([&] {
                return history->ReadSavedFile(id, file, Inspector::ComparisonImageLimit);
              }, work->cancel);
              work->current = ReadComparison([&] {
                return history->ReadCurrentFile(file, Inspector::ComparisonImageLimit);
              }, work->cancel);
              work->notice = "Comparison opened.";
            } else if (action == kSuggest) {
              const fs::path original(file.empty() ? history->SourcePath() : file);
              work->suggestion = SuggestCopy(path, original.filename(), file.empty());
              work->file = file;
              work->notice = "Review the new copy. Existing files will not be replaced.";
            } else {
              history->Restore(id, path, work->cancel, file);
              work->notice = "Restored copy: " + path;
            }
          } catch (const std::exception &error) {
            work->notice = error.what();
            work->rows.clear();
            work->store.reset();

            work->failed = true;
          }
        }
        --active;
        reply.SendMessage(kDone);
      }).detach();
    } catch (const std::exception &e) {
      --active;
      task.reset();
      Status(e.what());
      Update();
    }
  }
  void Finish() {
    if (!task) return;
    auto work = std::move(task);
    const std::lock_guard<std::mutex> guard(work->lock);
    Status(work->notice);
    if (work->store) {
      store = std::move(work->store);
      if (savedOnly) {
        auto label = "Original folder: " + store->SourcePath();
        header->SetText(label.c_str());
        header->SetToolTip(label.c_str());
      }
      SetViewVisible(choose, false);
      Clear();
      snapshot = work->snapshot;
      points.clear();
      removable = 0;
      const char *point;
      for (int32 i = 0; snapshot.FindString("point", i, &point) == B_OK; ++i) {
        points.emplace_back(point);
        if (i > 0 && !snapshot.GetBool("protected", i, true)) ++removable;
      }
      std::reverse(points.begin(), points.end());
      if (kind == kClean) cleanupNotice = work->notice;
      timeline->SetLimits(0, std::max<int32>(1, int32(points.size()) - 1));
      // Refresh retries the selected point if it still exists. Opening a store
      // or saving a new version selects the newest point.
      const auto selected = (kind == kRefresh || kind == kProtect || kind == kUnprotect || kind == kClean) ? std::find(points.begin(), points.end(), loading)
                                             : points.end();
      timeline->SetValue(selected != points.end() ? int32(selected - points.begin())
                              : points.empty() ? 0 : int32(points.size()) - 1);
      if (points.empty()) Status("No versions saved yet.");
      else Start(kLoad);
    } else if (kind == kCompareBytes && !work->failed && loading == Wanted()) {
      (new BAlert("Compare saved and current bytes", work->notice.c_str(), "Close"))->Go(nullptr);
    } else if (kind == kCompare && !work->failed) {
      ShowComparison(work->file, loading, work->saved, work->current);
    } else if (kind == kSuggest && !work->failed && loading == Wanted()) {
      pendingPoint = loading;
      pendingFile = std::move(work->file);
      copyPath->SetText(work->suggestion.c_str());
      copyPath->SetToolTip(work->suggestion.c_str());
      SetViewVisible(confirmRow, true);
    } else if (kind == kLoad) {
      if (Wanted() != loading) Start(kLoad);
      else if (work->failed) {
        Clear();
        Status("Could not load the selected version: " + work->notice);
      } else {
        Clear();
        for (auto &[path, entry] : work->rows) {
          std::string label = path + (S_ISDIR(entry.mode) ? "/" : "");
          for (char &c : label) if (c >= 0 && c < ' ') c = '?';
          if (!entry.change.empty()) label += "  ·  " + entry.change;
          rows.push_back(std::move(entry));
          list->AddItem(new BStringItem(label.c_str()));
        }
        loaded = loading;
        if (!cleanupNotice.empty()) Status(cleanupNotice + " " + work->notice);
      }
      cleanupNotice.clear();
    } else if (kind == kOpen) {
      configuredUnavailable = !savedOnly && !work->manual && !manual;
      choose->SetLabel(configuredUnavailable ? B_TRANSLATE("Automatic history settings…") : B_TRANSLATE("Choose history folder…"));
      SetViewVisible(choose, true);
    }
    manual |= work->manual;
    Update();
  }

  const std::string source;
  const int32 panel;
  const bool savedOnly;
  BButton *older, *newer, *nextChange, *refresh, *choose, *close = nullptr, *save = nullptr,
          *compare = nullptr, *compareBytes = nullptr, *one = nullptr, *all = nullptr, *cancel = nullptr;
  BButton *protect = nullptr, *cleanup = nullptr;
  int32 removable = 0;
  BMessage snapshot;
  std::string cleanupNotice;
  BSlider *timeline;
  BListView *list;
  BStringView *header, *notice;
  std::unique_ptr<BFilePanel> picker;
  std::shared_ptr<HistoryStore> store;
  std::shared_ptr<Task> task;
  uint32 kind = 0;
  bool manual = false, configuredUnavailable = false;
  std::string pendingPoint, pendingFile;
  BGroupView *confirmRow = nullptr, *actions = nullptr;
  BTextControl *copyPath = nullptr;
  BButton *confirm = nullptr, *back = nullptr;
  std::vector<std::string> points;
  std::vector<HistoryRow> rows;
  std::string loaded, loading;
};

class HistoryWindow : public BWindow {
public:
  explicit HistoryWindow(const char *source, bool savedOnly = false)
      : BWindow(BRect(140, 100, 770, 520), savedOnly ? "Saved folder history" : "Folder history",
                B_TITLED_WINDOW, B_AUTO_UPDATE_SIZE_LIMITS | B_ASYNCHRONOUS_CONTROLS),
        view(new HistoryView(source, -1, savedOnly)) {
    BLayoutBuilder::Group<>(this, B_VERTICAL, 0).Add(view);
    GetLayout()->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNLIMITED));
    auto screen = BScreen(this).Frame();
    ResizeTo(std::min(620.f, screen.Width() - 32), std::min(420.f, screen.Height() - 56));
    MoveOnScreen();
  }
  bool QuitRequested() override { return !view->Writing(); }
private:
  HistoryView *view;
};
}

bool FolderHistoryBusy() { return active.load() != 0; }
void OpenFolderHistory(const char *source) { (new HistoryWindow(source))->Show(); }
void OpenSavedFolderHistory() { (new HistoryWindow("", true))->Show(); }
BView *CreateHistoryPreview(const char *source, int32 pane) { return new HistoryView(source, pane); }
}
