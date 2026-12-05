// SPDX-License-Identifier: MIT
#include "DuplicateReview.h"
#include "ThemeTextView.h"
#include <Button.h>
#include <FilePanel.h>
#include <LayoutBuilder.h>
#include <ListView.h>
#include <RadioButton.h>
#include <Path.h>
#include <ScrollView.h>
#include <Window.h>
#include <algorithm>
#include <atomic>
#include <ctime>
#include <memory>
#include <mutex>
#include <thread>

namespace Listi {
namespace {
constexpr uint32 kAdd = 'duad', kChosen = 'duch', kRemove = 'durm', kSelection = 'duse',
                 kScan = 'dusc', kCancel = 'duca', kDone = 'dudn', kContents = 'duhc', kExactName = 'dunm', kSize = 'dusz';
std::atomic<int> active{0};
std::string DisplayPath(const std::string &path) {
  std::string out;
  for (unsigned char c : path) {
    if (c == '\\') out += "\\\\";
    else if (c < 32 || c == 127) {
      char escaped[5];
      snprintf(escaped, sizeof(escaped), "\\x%02x", c);
      out += escaped;
    } else out += char(c);
  }
  return out;
}

std::string Report(const DuplicateReview &review) {
  const bool names = review.mode == DuplicateMode::ExactName;
  std::string text = std::to_string(review.groups.size());
  if (names) text += " same-name";
  else if (review.mode == DuplicateMode::Size) text += " same-size";
  else text += " duplicate";
  text += review.groups.size() == 1 ? " group" : " groups";
  text += review.mode == DuplicateMode::Contents ? " verified by SHA-256." : ". Contents were not compared.";
  if (review.skipped) text += "\nIncomplete: " + std::to_string(review.skipped) +
      " skipped. First issue: " + DisplayPath(review.firstIssue);
  size_t groupNumber = 0, displayed = 0;
  for (const auto &group : review.groups) {
    text += "\n\nGroup " + std::to_string(++groupNumber) + " · " + std::to_string(group.size()) + " paths · ";
    if (names) {
      const auto &path = group.front().path;
      text += "Name: " + DisplayPath(path.substr(path.rfind('/') + 1));
    } else
      text += std::to_string(group.front().revision.st_size) + " bytes each";
    for (const auto &file : group) {
      if (displayed++ >= 2000) return text + "\nDisplay limit: only the first 2,000 paths are shown.";
      tm local{};
      char date[32] = "";
      if (localtime_r(&file.revision.st_mtime, &local))
        strftime(date, sizeof(date), "%Y-%m-%d %H:%M:%S", &local);
      text += "\n" + DisplayPath(file.path);
      if (names) text += "    " + std::to_string(file.revision.st_size) + " bytes";
      text += std::string("    Modified: ") + (*date ? date : "unknown");
      if (review.mode == DuplicateMode::Contents)
        text += "\n    BFS attributes: " + DisplayPath(file.attributeComparison);
      if (!file.xmpComparison.empty()) text += "\n    XMP sidecar: " + DisplayPath(file.xmpComparison);
    }
  }
  return text;
}
struct Task {
  std::atomic_bool cancel{false};
  std::mutex mutex;
  std::string report;
};

class ReviewWindow : public BWindow {
  BListView *folders;
  BRadioButton *contents, *exactName, *size;
  DuplicateMode mode = DuplicateMode::Contents;
  BTextView *results;
  BButton *add, *remove, *scan, *cancel;
  std::vector<std::string> paths;
  std::unique_ptr<BFilePanel> picker;
  std::shared_ptr<Task> task;
  void Controls() {
    contents->SetEnabled(!task);
    exactName->SetEnabled(!task);
    size->SetEnabled(!task);
    add->SetEnabled(!task);
    remove->SetEnabled(!task && folders->CurrentSelection() >= 0);
    scan->SetEnabled(!task && !paths.empty());
    cancel->SetEnabled(task && !task->cancel);
  }
  void Add(const std::string &path) {
    if (std::find(paths.begin(), paths.end(), path) != paths.end()) return;
    paths.push_back(path);
    folders->AddItem(new BStringItem(DisplayPath(path).c_str()));
    results->SetText("Choose Scan to review these folders.");
  }
  void SelectMode(DuplicateMode selected) {
    if (!task && mode != selected) {
      mode = selected;
      results->SetText("Match mode changed. Run a new scan.");
    }
    // A click queued just after Scan may already have changed a radio button.
    // Keep the visible selection consistent with the mode captured by the worker.
    switch (mode) {
    case DuplicateMode::Contents: contents->SetValue(B_CONTROL_ON); break;
    case DuplicateMode::ExactName: exactName->SetValue(B_CONTROL_ON); break;
    case DuplicateMode::Size: size->SetValue(B_CONTROL_ON); break;
    }
  }
  void Start() {
    if (task || paths.empty()) return;
    try {
      task = std::make_shared<Task>();
      ++active;
      try {
        std::thread([state = task, roots = paths, mode = mode, reply = BMessenger(this)] {
          std::string report;
          try {
            TransferControl control;
            control.proceed = [&] { return !state->cancel; };
            report = Report(ReviewDuplicates(roots, control, mode));
          } catch (const Cancelled &) { report = "Scan canceled. No results shown."; }
          catch (const std::exception &e) { report = std::string("Incomplete scan: ") + e.what(); }
          {
            std::lock_guard<std::mutex> lock(state->mutex);
            state->report = std::move(report);
          }
          --active;
          reply.SendMessage(kDone);
        }).detach();
      } catch (...) { --active; throw; }
      if (mode == DuplicateMode::Size) results->SetText("Scanning for equal file sizes…");
      else if (mode == DuplicateMode::ExactName) results->SetText("Scanning for exact file names…");
      else results->SetText("Scanning folders and verifying contents…");
    } catch (const std::exception &e) {
      task.reset();
      results->SetText(e.what());
    }
    Controls();
  }
public:
  explicit ReviewWindow(const std::string &current)
      : BWindow(BRect(100, 90, 860, 570), "Find duplicate files", B_TITLED_WINDOW,
                B_AUTO_UPDATE_SIZE_LIMITS) {
    folders = new BListView("duplicate folders");
    folders->SetSelectionMessage(new BMessage(kSelection));
    contents = new BRadioButton("duplicate contents", "Same contents (SHA-256)", new BMessage(kContents));
    exactName = new BRadioButton("duplicate exact name", "Same file name (exact)", new BMessage(kExactName));
    size = new BRadioButton("duplicate size", "Same file size (bytes)", new BMessage(kSize));
    add = new BButton("add duplicate folders", "Add folders…", new BMessage(kAdd));
    remove = new BButton("Remove from scan", new BMessage(kRemove));
    scan = new BButton("scan duplicate folders", "Scan", new BMessage(kScan));
    cancel = new BButton("Cancel scan", new BMessage(kCancel));
    auto *roots = new BScrollView("chosen folders", folders, 0, false, true);
    roots->SetExplicitMinSize(BSize(360, 64));
    results = new ThemeTextView("duplicate results", B_DOCUMENT_BACKGROUND_COLOR, B_DOCUMENT_TEXT_COLOR);
    results->MakeEditable(false);
    results->SetText("Add local folders to review.");
    BLayoutBuilder::Group<>(this, B_VERTICAL).SetInsets(B_USE_WINDOW_SPACING)
        .AddGroup(B_HORIZONTAL).Add(contents).Add(exactName).Add(size).AddGlue().End()
        .Add(roots, 0).AddGroup(B_HORIZONTAL).Add(add).Add(remove).AddGlue().Add(cancel).Add(scan).End()
        .Add(new BScrollView("verified groups", results, 0, false, true));
    contents->SetValue(B_CONTROL_ON);
    if (!current.empty() && current.front() == '/') Add(current);
    Controls();
    MoveOnScreen();
  }
  ~ReviewWindow() override { if (task) task->cancel = true; }
  void MessageReceived(BMessage *m) override {
    switch (m->what) {
    case kAdd: {
      if (task) return;
      if (!picker) {
        BMessenger target(this);
        BMessage chosen(kChosen);
        picker = std::make_unique<BFilePanel>(B_OPEN_PANEL, &target, nullptr, B_DIRECTORY_NODE, true, &chosen);
        picker->Window()->SetTitle("Choose folders to scan");
      }
      picker->Show();
      break;
    }
    case kChosen: {
      if (task) return;
      entry_ref ref;
      for (int32 i = 0; m->FindRef("refs", i, &ref) == B_OK; ++i) {
        BPath path(&ref);
        if (path.InitCheck() == B_OK) Add(path.Path());
      }
      Controls();
      break;
    }
    case kRemove: {
      int32 i = folders->CurrentSelection();
      if (!task && i >= 0) {
        paths.erase(paths.begin() + i);
        delete folders->RemoveItem(i);
        results->SetText("Folders changed. Run a new scan.");
      }
      Controls();
      break;
    }
    case kContents: SelectMode(DuplicateMode::Contents); break;
    case kExactName: SelectMode(DuplicateMode::ExactName); break;
    case kSize: SelectMode(DuplicateMode::Size); break;
    case kSelection: Controls(); break;
    case kScan: Start(); break;
    case kCancel:
      if (task) task->cancel = true;
      Controls();
      break;
    case kDone: {
      if (!task) return;
      auto finished = std::move(task);
      std::lock_guard<std::mutex> lock(finished->mutex);
      results->SetText(finished->cancel ? "Scan canceled. No results shown." : finished->report.c_str());
      Controls();
      break;
    }
    default: BWindow::MessageReceived(m);
    }
  }
};
}
bool DuplicateReviewBusy() { return active.load() != 0; }
void OpenDuplicateReview(const std::string &current) { (new ReviewWindow(current))->Show(); }
}
