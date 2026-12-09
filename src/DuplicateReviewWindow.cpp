#include <StringView.h>
#include "ExclusiveFileOutput.h"
// SPDX-License-Identifier: MIT
#include "CrossFolderDuplicates.h"
#include "UnavailableVolume.h"
#include "ThemeTextView.h"
#include <Button.h>
#include <CheckBox.h>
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
#include <limits>
#include <set>
#include <thread>
#include <Catalog.h>

#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "DuplicateReviewWindow"


namespace Listi {
namespace {
constexpr uint32 kPickReport = 'dcpr', kSaveReport = 'dcsr';
constexpr uint32 kAdd = 'duad', kChosen = 'duch', kRemove = 'durm', kSelection = 'duse',
                 kCoverage = 'ducv', kScan = 'dusc', kCancel = 'duca', kDone = 'dudn', kContents = 'duhc', kExactName = 'dunm', kSize = 'dusz';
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
  constexpr size_t displayLimit = 2000;
  size_t groupNumber = 0, displayed = 0, total = 0;
  for (const auto &group : review.groups) {
    total += group.size();
    if (displayed == displayLimit) continue;
    text += "\n\nGroup " + std::to_string(++groupNumber) + " · " + std::to_string(group.size()) + " paths · ";
    if (names) {
      const auto &path = group.front().path;
      text += "Name: " + DisplayPath(path.substr(path.rfind('/') + 1));
    } else
      text += std::to_string(group.front().revision.st_size) + " bytes each";
    if (review.mode == DuplicateMode::Contents) {
      std::set<std::pair<dev_t, ino_t>> objects;
      for (const auto &file : group)
        objects.emplace(file.revision.st_dev, file.revision.st_ino);
      const uintmax_t extra = objects.size() - 1;
      const uintmax_t bytes = group.front().revision.st_size;
      text += "\nDistinct files: " + std::to_string(objects.size()) +
              ". Logical bytes beyond one copy: ";
      if (extra && bytes > std::numeric_limits<uintmax_t>::max() / extra)
        text += "too large to total";
      else
        text += std::to_string(extra * bytes);
      text += " (not a free-space estimate).";
    }
    for (const auto &file : group) {
      if (displayed == displayLimit) break;
      ++displayed;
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
  if (displayed < total)
    text += "\nDisplay limit: showing " + std::to_string(displayed) + " of " +
            std::to_string(total) + " paths.";
  return text;
}
std::string MissingXmpReport(const DuplicateReview &review) {
  std::string paths;
  size_t missing = 0, unknown = 0, unchecked = 0;
  for (const auto &group : review.groups) {
    for (const auto &file : group) {
      switch (file.xmpFinding) {
      case XmpFinding::Missing:
        if (++missing <= 2000) paths += "\n" + DisplayPath(file.path);
        break;
      case XmpFinding::Unverified: ++unknown; break;
      case XmpFinding::NotExamined: ++unchecked; break;
      case XmpFinding::Present: break;
      }
    }
  }
  std::string text = "Missing XMP among verified duplicate groups: " + std::to_string(missing)
      + "\nUnverified: " + std::to_string(unknown) + "; not examined for XMP: " + std::to_string(unchecked);
  if (review.skipped)
    text += "\nIncomplete duplicate scan: " + std::to_string(review.skipped)
        + " skipped. First issue: " + DisplayPath(review.firstIssue);
  if (missing > 2000) text += "\nOnly the first 2,000 matching paths are shown.";
  return text + paths;
}
struct Task {
  std::atomic_bool cancel{false};
  std::mutex mutex;
  std::string report, fullReport;
};

class ReviewWindow : public BWindow {
  BListView *folders;
  BButton *exportReport;
  BStringView *exportStatus;
  std::unique_ptr<BFilePanel> savePanel;
  std::string fullReport;
  int64 generation = 0;
  void ClearExport() {
    savePanel.reset();
    fullReport.clear();
    ++generation;
    exportReport->SetEnabled(false);
    exportStatus->SetText("");
  }
  BCheckBox *crossFolder, *missingXmp;
  BRadioButton *contents, *exactName, *size;
  DuplicateMode mode = DuplicateMode::Contents;
  BTextView *results;
  BButton *add, *remove, *scan, *cancel, *coverage;
  std::vector<std::string> paths;
  std::unique_ptr<BFilePanel> picker;
  std::shared_ptr<Task> task;
  void Controls() {
    const bool eligible = paths.size() == 2 && mode == DuplicateMode::Contents;
    if (mode != DuplicateMode::Contents) missingXmp->SetValue(B_CONTROL_OFF);
    missingXmp->SetEnabled(!task && mode == DuplicateMode::Contents);
    if (!eligible) crossFolder->SetValue(B_CONTROL_OFF);
    crossFolder->SetEnabled(!task && eligible);
    contents->SetEnabled(!task);
    exactName->SetEnabled(!task);
    size->SetEnabled(!task);
    add->SetEnabled(!task);
    remove->SetEnabled(!task && folders->CurrentSelection() >= 0);
    coverage->SetEnabled(!task && paths.size() == 2);
    scan->SetEnabled(!task && !paths.empty());
    cancel->SetEnabled(task && !task->cancel);
  }
  void Add(const std::string &path) {
    if (std::find(paths.begin(), paths.end(), path) != paths.end()) return;
    ClearExport();
    paths.push_back(path);
    folders->AddItem(new BStringItem(DisplayPath(path).c_str()));
    results->SetText(B_TRANSLATE("Choose Scan to review these folders."));
  }
  void SelectMode(DuplicateMode selected) {
    if (!task && mode != selected) {
      ClearExport();
      mode = selected;
      results->SetText(B_TRANSLATE("Match mode changed. Run a new scan."));
    }
    Controls();
    // A click queued just after Scan may already have changed a radio button.
    // Keep the visible selection consistent with the mode captured by the worker.
    switch (mode) {
    case DuplicateMode::Contents: contents->SetValue(B_CONTROL_ON); break;
    case DuplicateMode::ExactName: exactName->SetValue(B_CONTROL_ON); break;
    case DuplicateMode::Size: size->SetValue(B_CONTROL_ON); break;
    }
  }
  void Start(bool checkArchive = false) {
    if (task || paths.empty() || (checkArchive && paths.size() != 2)) return;
    try {
      ClearExport();
      task = std::make_shared<Task>();
      ++active;
      try {
        std::thread([state = task, roots = paths, mode = mode, checkArchive,
                     onlyMissing = mode == DuplicateMode::Contents && missingXmp->Value() == B_CONTROL_ON,
                     cross = crossFolder->Value() == B_CONTROL_ON, reply = BMessenger(this)] {
          std::string report;
          try {
            TransferControl control;
            control.proceed = [&] { return !state->cancel; };
            if (checkArchive)
              report = ReviewArchiveCoverage(roots, control, &state->fullReport);
            else {
              if (cross) {
                for (const auto &path : roots)
                  if (InterruptedVolumes().ContainsResolved(path))
                    throw std::runtime_error(kUnavailableVolumeText);
              }
              const auto scanRoots = cross ? DistinctReviewRoots(roots) : roots;
              auto review = ReviewDuplicates(scanRoots, control, mode);
              if (cross) KeepCrossFolderGroups(review, scanRoots);
              report = onlyMissing ? MissingXmpReport(review) : Report(review);
              if (cross)
                report = "Only content groups with paths in both folders. Not proof of an independent backup.\n" + report;
            }
          } catch (const Cancelled &) { report = "Scan canceled. No results shown."; }
          catch (const std::exception &e) { state->fullReport.clear(); report = std::string("Incomplete scan: ") + e.what(); }
          {
            std::lock_guard<std::mutex> lock(state->mutex);
            state->report = std::move(report);
          }
          --active;
          reply.SendMessage(kDone);
        }).detach();
      } catch (...) { --active; throw; }
      if (checkArchive) results->SetText(B_TRANSLATE("Checking the first folder against the second by SHA-256…"));
      else if (mode == DuplicateMode::Size) results->SetText(B_TRANSLATE("Scanning for equal file sizes…"));
      else if (mode == DuplicateMode::ExactName) results->SetText(B_TRANSLATE("Scanning for exact file names…"));
      else results->SetText(B_TRANSLATE("Scanning folders and verifying contents…"));
    } catch (const std::exception &e) {
      task.reset();
      results->SetText(e.what());
    }
    Controls();
  }
public:
  explicit ReviewWindow(const std::string &current)
      : BWindow(BRect(100, 90, 860, 570), B_TRANSLATE("Find duplicate files"), B_TITLED_WINDOW,
                B_AUTO_UPDATE_SIZE_LIMITS) {
    folders = new BListView("duplicate folders");
    folders->SetSelectionMessage(new BMessage(kSelection));
    contents = new BRadioButton("duplicate contents", B_TRANSLATE("Same contents (SHA-256)"), new BMessage(kContents));
    exactName = new BRadioButton("duplicate exact name", B_TRANSLATE("Same file name (exact)"), new BMessage(kExactName));
    size = new BRadioButton("duplicate size", B_TRANSLATE("Same file size (bytes)"), new BMessage(kSize));
    missingXmp = new BCheckBox("missing xmp", B_TRANSLATE("Report only duplicate images missing XMP"), nullptr);
    crossFolder = new BCheckBox("cross-folder groups", B_TRANSLATE("Only verified matches spanning both folders"), nullptr);
    add = new BButton("add duplicate folders", B_TRANSLATE("Add folders…"), new BMessage(kAdd));
    remove = new BButton(B_TRANSLATE("Remove from scan"), new BMessage(kRemove));
    exportReport = new BButton("export coverage", B_TRANSLATE("Save complete coverage report…"), new BMessage(kPickReport));
    exportReport->SetEnabled(false);
    exportStatus = new BStringView("coverage save status", "");
    coverage = new BButton("archive coverage", B_TRANSLATE("Check first folder against second archive"), new BMessage(kCoverage));
    scan = new BButton("scan duplicate folders", B_TRANSLATE("Scan"), new BMessage(kScan));
    cancel = new BButton(B_TRANSLATE("Cancel scan"), new BMessage(kCancel));
    auto *roots = new BScrollView("chosen folders", folders, 0, false, true);
    roots->SetExplicitMinSize(BSize(360, 64));
    results = new ThemeTextView("duplicate results", B_DOCUMENT_BACKGROUND_COLOR, B_DOCUMENT_TEXT_COLOR);
    results->MakeEditable(false);
    results->SetText(B_TRANSLATE("Add local folders to review."));
    BLayoutBuilder::Group<>(this, B_VERTICAL).SetInsets(B_USE_WINDOW_SPACING)
        .AddGroup(B_HORIZONTAL).Add(contents).Add(exactName).Add(size).AddGlue().End()
        .Add(missingXmp).Add(crossFolder).AddGroup(B_HORIZONTAL).Add(coverage).Add(exportReport).End().Add(exportStatus)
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
        picker->Window()->SetTitle(B_TRANSLATE("Choose folders to scan"));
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
        ClearExport();
        paths.erase(paths.begin() + i);
        delete folders->RemoveItem(i);
        results->SetText(B_TRANSLATE("Folders changed. Run a new scan."));
      }
      Controls();
      break;
    }
    case kContents: SelectMode(DuplicateMode::Contents); break;
    case kExactName: SelectMode(DuplicateMode::ExactName); break;
    case kSize: SelectMode(DuplicateMode::Size); break;
    case kSelection: Controls(); break;
    case kPickReport: {
      if (task || fullReport.empty()) return;
      if (savePanel && savePanel->IsShowing()) { savePanel->Show(); return; }
      BMessenger target(this);
      BMessage save(kSaveReport);
      save.AddInt64("snapshot", generation);
      savePanel = std::make_unique<BFilePanel>(B_SAVE_PANEL, &target, nullptr, 0, false, &save);
      savePanel->SetSaveText("archive-coverage.txt");
      savePanel->Show();
      break;
    }
    case kSaveReport: {
      if (task || fullReport.empty() || m->GetInt64("snapshot", -1) != generation) return;
      try {
        entry_ref ref;
        const char *leaf;
        if (m->FindRef("directory", &ref) != B_OK || m->FindString("name", &leaf) != B_OK)
          throw std::runtime_error("No save destination.");
        BPath folder(&ref);
        if (folder.InitCheck() != B_OK) throw std::runtime_error("Destination unavailable.");
        SaveArchiveCoverage(folder.Path(), leaf, fullReport);
        exportStatus->SetText(B_TRANSLATE("Complete coverage report saved."));
      } catch (const OutputNotConfirmed &e) {
        exportStatus->SetText((std::string("Save not confirmed: ") + e.what()).c_str());
      } catch (const std::exception &e) {
        exportStatus->SetText((std::string("Report not saved: ") + e.what()).c_str());
      }
      break;
    }
    case kCoverage: Start(true); break;
    case kScan: Start(); break;
    case kCancel:
      if (task) task->cancel = true;
      Controls();
      break;
    case kDone: {
      if (!task) return;
      auto finished = std::move(task);
      std::lock_guard<std::mutex> lock(finished->mutex);
      results->SetText(finished->cancel ? B_TRANSLATE("Scan canceled. No results shown.") : finished->report.c_str());
      if (!finished->cancel) fullReport = std::move(finished->fullReport);
      exportReport->SetEnabled(!fullReport.empty());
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
