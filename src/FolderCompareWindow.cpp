// SPDX-License-Identifier: MIT
#include "AdaptiveScrollView.h"
#include "ColumnRows.h"
#include "FolderCompare.h"
#include "MessageTemplate.h"
#include "FolderCompareInspection.h"
#include "FolderSyncReview.h"
#include "ComparisonBaseline.h"
#include "ComparedCopyJob.h"
#include "ComparisonProfile.h"
#include "ApplicationServices.h"
#include "GitHubEpoch.h"
#include "MainWindow.h"
#include "FileOperation.h"
#include "PathList.h"
#include "ThemeTextView.h"
#include <Layout.h>
#include <Application.h>
#include <Button.h>
#include <CheckBox.h>
#include "AdaptiveColumnList.h"
#include <ColumnTypes.h>
#include <FilePanel.h>
#include <LayoutBuilder.h>
#include <MessageRunner.h>
#include <MenuField.h>
#include <PopUpMenu.h>
#include <Path.h>
#include <ScrollView.h>
#include <StringView.h>
#include <TextControl.h>
#include <TextView.h>
#include <Window.h>
#include <algorithm>
#include <atomic>
#include <cstdint>
#include <limits>
#include <memory>
#include <mutex>
#include <set>
#include <thread>
#include <Catalog.h>

#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "FolderCompareWindow"

namespace {
std::atomic<int> activeComparisons{0};
constexpr uint32 kPathsChanged = 'cmpc', kIgnoreChanged = 'cmig',
                 kPermissionsChanged = 'cmpe', kTimeChanged = 'cmmc',
                 kSaveProfile = 'cmpv', kLoadProfile = 'cmpl';
constexpr uint32 kCopySelected = 'cmcp', kQuick = 'cmqu', kHash = 'cmha', kDone = 'cmdn',
                 kTick = 'cmtk', kCancel = 'cmca', kFilter = 'cmfi',
                 kSelected = 'cmse', kBrowse = 'cmbr', kChosen = 'cmch',
                 kSaveBaseline = 'cbsb', kProject = 'cmpr', kConfirmCopy = 'cmcf', kDirection = 'cmdr';
constexpr uint32 kUpdateSelected = 'cmup', kReviewSync = 'csyv';
constexpr uint32 kInspectTextDifference = 'cmtd';
constexpr uint32 kInspectByteDifference = 'cmbd';
BTextView *Text(const char *name, float height) {
  auto v =
      new ThemeTextView(name, B_PANEL_BACKGROUND_COLOR, B_PANEL_TEXT_COLOR);
  v->MakeEditable(false);
  v->SetWordWrap(true);
  v->SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
  v->SetExplicitMinSize(BSize(0, height));
  return v;
}
class ByteField : public BStringField {

public:
  const int64_t bytes;
  explicit ByteField(int64_t value)
      : BStringField(value < 0 ? "" : std::to_string(value).c_str()),
        bytes(value) {}
};

class ByteColumn : public BStringColumn {
public:
  explicit ByteColumn(const char *label)
      : BStringColumn(label, 100, 60, 300, B_TRUNCATE_END) {}

  int CompareFields(BField *a, BField *b) override {
    const auto left = static_cast<ByteField *>(a)->bytes;
    const auto right = static_cast<ByteField *>(b)->bytes;
    return (left > right) - (left < right);
  }
};

// Shown text only; the engine labels stay English for logs and tests.
const char *StateLabel(Listi::CompareState s) {
  switch (s) {
  case Listi::CompareState::OnlyLeft:
    return B_TRANSLATE("Only in left");
  case Listi::CompareState::OnlyRight:
    return B_TRANSLATE("Only in right");
  case Listi::CompareState::TypeDifferent:
    return B_TRANSLATE("Different entry types");
  case Listi::CompareState::PotentialCaseCollision:
    return B_TRANSLATE("Potential case collision");
  case Listi::CompareState::SizeDifferent:
    return B_TRANSLATE("Different sizes");
  case Listi::CompareState::ContentDifferent:
    return B_TRANSLATE("Different content");
  case Listi::CompareState::SizeMatch:
    return B_TRANSLATE("Same size, content unchecked");
  case Listi::CompareState::Verified:
    return B_TRANSLATE("SHA-256 match");
  case Listi::CompareState::PermissionsDifferent:
    return B_TRANSLATE("SHA-256 match, permissions differ");
  case Listi::CompareState::ModificationTimesDifferent:
    return B_TRANSLATE("SHA-256 match, modified times differ");
  case Listi::CompareState::PermissionsAndModificationTimesDifferent:
    return B_TRANSLATE("SHA-256 match, modes and times differ");
  case Listi::CompareState::DirectoryMatch:
    return B_TRANSLATE("Folder in both");
  case Listi::CompareState::LinkMatch:
    return B_TRANSLATE("Same link target (not followed)");
  case Listi::CompareState::LinkTargetDifferent:
    return B_TRANSLATE("Different link targets (not followed)");
  case Listi::CompareState::Unverified:
    return B_TRANSLATE("Not verified");
  case Listi::CompareState::Error:
    return B_TRANSLATE("Read/check error");
  }
  return B_TRANSLATE("Unknown");
}
const char *PlanLabel(Listi::ComparePlan plan) {
  switch (plan) {
  case Listi::ComparePlan::CopyFile:
    return B_TRANSLATE("Copy candidate");
  case Listi::ComparePlan::CopyAlongside:
    return B_TRANSLATE("Copy alongside (.incoming)");
  case Listi::ComparePlan::MissingFolder:
    return B_TRANSLATE("Missing folder");
  case Listi::ComparePlan::CreateEmptyFolder:
    return B_TRANSLATE("Create empty folder");
  case Listi::ComparePlan::MissingLocalFile:
    return B_TRANSLATE("Missing local file");
  case Listi::ComparePlan::LocalNotListed:
    return B_TRANSLATE("Keep local: not listed on FTP");
  case Listi::ComparePlan::KeepLeft:
    return B_TRANSLATE("Keep on left");
  case Listi::ComparePlan::KeepRight:
    return B_TRANSLATE("Keep on right");
  case Listi::ComparePlan::Conflict:
    return B_TRANSLATE("Conflict: review");
  case Listi::ComparePlan::UncheckedContent:
    return B_TRANSLATE("Contents unchecked");
  case Listi::ComparePlan::Review:
    return B_TRANSLATE("Not planned: review");
  case Listi::ComparePlan::None:
    return "";
  }
  return "";
}
struct Row : BRow {
  size_t index;
  Row(const Listi::CompareEntry &e, size_t i, const char *history) : index(i) {
    SetField(new BStringField(Listi::DisplayPathBytes(e.relative).c_str()), 0);
    SetField(new BStringField(StateLabel(e.state)), 1);
    SetField(new ByteField(e.leftBytes), 2);
    SetField(new ByteField(e.rightBytes), 3);
    SetField(new BStringField(e.copyOutcome.empty() ? PlanLabel(e.plan) : e.copyOutcome.c_str()), 4);
    SetField(new BStringField(history), 5);
  }
};
struct WorkState {
  std::atomic<bool> cancel{false};
  std::atomic<uint64_t> bytes{0};
  std::mutex mutex;
  Listi::CompareResult result;
  Listi::ComparisonHistory history;
  Listi::ComparedCopyBatch batch;
  std::string inspection, updateReceipt, syncReceipt;
  size_t inspectedRow = 0;
};
class CompareWindow : public BWindow {
  BTextControl *left, *right, *ignore, *ignoreDirectories;
  BButton *copy, *confirm, *quick, *hash, *project, *cancel, *browseLeft, *browseRight;
  BButton *inspectText, *inspectBytes, *update, *reviewSync;
  BCheckBox *matches, *conflictsOnly, *fromRight, *permissions;
  BMenuField *modificationTimes;
  BTextView *summary, *detail;
  Listi::AdaptiveColumnList *rows;
  BStringColumn *planColumn, *historyColumn;
  BButton *saveBaseline, *saveProfile, *loadProfile;
  Listi::ComparisonHistory history;
  std::unique_ptr<BFilePanel> picker;
  std::unique_ptr<BMessageRunner> timer, accountWatch;
  uint64_t watchedLogout = 0, watchedPurge = 0;
  bool lostGitHubAccess = false;
  bool gitHubPlan = false, localFolders = false;
  CompareThreadFactory startThread;
  Listi::GhostPublisher leftPane, rightPane;
  void PublishGhosts(const Listi::CompareResult *plan = nullptr) {
    if (leftPane) leftPane(plan && plan->rightToLeft ? plan->ghosts : nullptr);
    if (rightPane) rightPane(plan && !plan->rightToLeft ? plan->ghosts : nullptr);
  }
  std::shared_ptr<WorkState> work;
  Listi::CompareResult result;
  Listi::ComparedCopyBatch batch;
  bool busy = false, closing = false, haveResults = false;
  std::string heading, comparedLeft, comparedRight, comparedIgnore, comparedIgnoreDirectories;
  bool copying = false, inspecting = false, showingConfirmation = false, comparedPermissions = false;
  Listi::ModificationTimeCheck comparedModificationTimes = Listi::ModificationTimeCheck::Off;
  std::vector<size_t> pendingCopy;
  bool updating = false, syncing = false;
  int64 syncReviewID = 0;
  std::vector<Listi::SyncRow> pendingSync;
  bool SyncAvailable() const {
    return !busy && pendingCopy.empty() && haveResults && ComparedCriteriaCurrent() &&
           history.hasBaseline && Listi::BaselineEligible(result);
  }
  void ReviewSync() {
    if (!pendingSync.empty() || !SyncAvailable()) return;
    try {
      pendingSync = Listi::PreviewFolderSync(result, history);
      if (pendingSync.empty()) {
        detail->SetText(B_TRANSLATE("No differences to review for two-way sync."));
        return;
      }
      Listi::ShowFolderSyncReview(*this, result, pendingSync, ++syncReviewID);
      Controls();
    } catch (const std::exception &error) {
      pendingSync.clear();
      detail->SetText(error.what());
      Controls();
    }
  }
  void FinishSyncReview(const BMessage &reply) {
    if (reply.GetInt64("review", -1) != syncReviewID || pendingSync.empty()) return;
    auto plan = std::move(pendingSync);
    pendingSync.clear();
    Controls();
    if (!reply.HasData("choices", B_RAW_TYPE)) {
      detail->SetText(B_TRANSLATE("Sync cancelled. No files were changed."));
      return;
    }
    const void *data = nullptr;
    ssize_t size = 0;
    if (!SyncAvailable() || reply.FindData("choices", B_RAW_TYPE, &data, &size) != B_OK ||
        size < 0 || static_cast<size_t>(size) != plan.size()) {
      detail->SetText(B_TRANSLATE("Sync review is no longer valid. Compare again. No files were changed."));
      return;
    }
    const uint8 *bytes = static_cast<const uint8 *>(data);
    std::vector<Listi::SyncDirection> choices;
    choices.reserve(plan.size());
    for (size_t i = 0; i < plan.size(); ++i) {
      const auto choice = static_cast<Listi::SyncDirection>(bytes[i]);
      if (choice != Listi::SyncDirection::Skip &&
          !(choice == Listi::SyncDirection::LeftToRight && plan[i].leftToRight) &&
          !(choice == Listi::SyncDirection::RightToLeft && plan[i].rightToLeft)) {
        detail->SetText(B_TRANSLATE("Unrecognized sync approval. No files were changed."));
        return;
      }
      choices.push_back(choice);
    }
    work.reset();
    try {
      work = std::make_shared<WorkState>();
      work->result = std::move(result);
      work->history = std::move(history);
      const BMessenger target(this);
      startThread([state = work, target, plan = std::move(plan), choices = std::move(choices)] {
        Listi::TransferControl control;
        control.proceed = [state] { return !state->cancel.load(); };
        std::string receipt;
        try {
          receipt = Listi::ApplyFolderSync(state->result, state->history, plan, choices, control);
        } catch (const std::exception &error) {
          receipt = Listi::FillTemplate(B_TRANSLATE("Sync not confirmed: %error%"), {{"%error%", error.what()}});
        }
        {
          std::lock_guard<std::mutex> lock(state->mutex);
          state->syncReceipt = std::move(receipt);
        }
        target.SendMessage(kDone);
      }).detach();
    } catch (const std::exception &error) {
      if (work) {
        result = std::move(work->result);
        history = std::move(work->history);
      }
      detail->SetText((Listi::FillTemplate(B_TRANSLATE("Could not start sync: %error%"), {{"%error%", error.what()}})).c_str());
      Controls();
      return;
    }
    syncing = busy = true;
    ++activeComparisons;
    PublishGhosts();
    Controls();
    detail->SetText("");
    summary->SetText(B_TRANSLATE("Applying approved sync rows. Checking each source and target before copying."));
  }
  std::string summaryBeforePreview;
  void EnableInspection() {
    auto *row = static_cast<Row *>(rows->CurrentSelection());
    const bool enabled = !busy && pendingCopy.empty() && haveResults && ComparedCriteriaCurrent() &&
                         row && !rows->CurrentSelection(row) &&
                         Listi::CanInspectComparedPair(result, row->index);
    inspectText->SetEnabled(enabled);
    inspectBytes->SetEnabled(enabled);
  }
  void InspectSelection(Listi::CompareInspection mode) {
    EnableInspection();
    if (!inspectText->IsEnabled()) return;
    const auto *row = static_cast<Row *>(rows->CurrentSelection());
    try {
      work.reset();
      work = std::make_shared<WorkState>();
      work->result = std::move(result);
      work->batch = std::move(batch);
      work->inspectedRow = row->index;
      const BMessenger target(this);
      startThread([state = work, target, mode] {
        Listi::TransferControl control;
        control.proceed = [state] { return !state->cancel.load(); };
        auto inspection = Listi::InspectComparedPair(state->result, state->inspectedRow, mode, control);
        {
          std::lock_guard<std::mutex> lock(state->mutex);
          state->inspection = std::move(inspection);
        }
        target.SendMessage(kDone);
      }).detach();
    } catch (const std::exception &error) {
      if (work) {
        result = std::move(work->result);
        batch = std::move(work->batch);
      }
      detail->SetText((Listi::FillTemplate(B_TRANSLATE("Could not start file inspection: %error%"), {{"%error%", error.what()}})).c_str());
      return;
    }
    inspecting = busy = true;
    ++activeComparisons;
    Controls();
    detail->SetText(B_TRANSLATE("Inspecting the selected files. No files are changed."));
  }
  void EnableCopy() {
    bool files = false, folders = false;
    if (!busy && haveResults && ComparedCriteriaCurrent() && result.CanCopy() && !result.projectCopies) {
      for (auto *row = rows->CurrentSelection(); row; row = rows->CurrentSelection(row)) {
        const auto index = static_cast<Row *>(row)->index;
        if (index >= result.entries.size() || !result.entries[index].copyOutcome.empty())
          continue;
        files |= bool(result.entries[index].copyFile);
        folders |= bool(result.entries[index].emptyFolder);
      }
    }
    const bool rightToLeft = fromRight->Value() == B_CONTROL_ON;
    if (folders)
      copy->SetLabel(files ? B_TRANSLATE("Copy files and create folders")
                           : rightToLeft ? B_TRANSLATE("Create empty folders on left") : B_TRANSLATE("Create empty folders on right"));
    else
      copy->SetLabel(rightToLeft ? B_TRANSLATE("Copy selected right to left") : B_TRANSLATE("Copy selected left to right"));
    copy->SetEnabled(pendingCopy.empty() && (files || folders));
    auto *row = static_cast<Row *>(rows->CurrentSelection());
    update->SetEnabled(!busy && pendingCopy.empty() && haveResults && ComparedCriteriaCurrent() &&
        rightToLeft == result.rightToLeft && row && !rows->CurrentSelection(row) &&
        std::binary_search(history.updateRows.begin(), history.updateRows.end(), row->index) &&
        Listi::CanUpdateComparedFile(result, row->index));

  }
  void UpdateGitHubPaths() {
    bool gitHub = false;
    gitHubPlan = false;
    localFolders = false;
    try {
      const auto a = Listi::ParseLocation(left->Text()), b = Listi::ParseLocation(right->Text());
      gitHub = a.GitHub() || b.GitHub();
      localFolders = *left->Text() && *right->Text() && a.Local() && b.Local();
      gitHubPlan = (a.GitHub() && b.Local()) || (b.GitHub() && a.Local());
      if (gitHubPlan) fromRight->SetValue(b.GitHub() ? B_CONTROL_ON : B_CONTROL_OFF);
    } catch (const std::runtime_error &) {
      // A partially edited address is validated when the comparison starts.
      gitHub = Listi::GitHubPath(left->Text()) || Listi::GitHubPath(right->Text());
    }
    fromRight->SetLabel(gitHubPlan ? B_TRANSLATE("GitHub is the source") : B_TRANSLATE("Copy from right to left"));
    if (gitHub && !accountWatch) {
      watchedLogout = Listi::gitHubLastLogout.load();
      watchedPurge = Listi::GitHubObservations::privatePurge.load();
      BMessage tick(kTick);
      accountWatch = std::make_unique<BMessageRunner>(BMessenger(this), &tick, 250000);
    } else if (!gitHub)
      accountWatch.reset();
  }
  Listi::ModificationTimeCheck SelectedModificationTimes() const {
    const auto *selected = modificationTimes->Menu()->FindMarked();
    if (!selected)
      return Listi::ModificationTimeCheck::Off;
    return static_cast<Listi::ModificationTimeCheck>(selected->Message()->GetInt32("seconds", -1));
  }
  Listi::CompareCriteria CurrentCriteria(bool checksum) const {
    return {checksum, ignore->Text(), ignoreDirectories->Text(),
            permissions->Value() == B_CONTROL_ON, SelectedModificationTimes()};
  }
  void SaveProfile() {
    if (!saveProfile->IsEnabled())
      return;
    UpdateGitHubPaths();
    if (!localFolders) {
      Controls();
      return;
    }
    BPopUpMenu methods("Profile comparison method", false, false);
    auto *quickMethod = new BMenuItem(B_TRANSLATE("Save names and sizes profile"), nullptr);
    const auto criteria = CurrentCriteria(false);
    quickMethod->SetEnabled(!criteria.comparePermissions &&
                            criteria.modificationTimes == Listi::ModificationTimeCheck::Off);
    methods.AddItem(quickMethod);
    methods.AddItem(new BMenuItem(B_TRANSLATE("Save SHA-256 profile"), nullptr));
    if (const auto *selected = methods.Go(saveProfile->ConvertToScreen(saveProfile->Bounds().LeftBottom()),
                                          false, true, false)) {
      try {
        Listi::SaveComparisonProfile(SettingsPath("Listi_compare_profile").String(),
                                     CurrentCriteria(selected != quickMethod));
        summary->SetText(B_TRANSLATE("Comparison profile saved. Only criteria were stored."));
      } catch (const std::exception &error) {
        summary->SetText(error.what());
      }
    }
  }
  void LoadProfile() {
    if (!loadProfile->IsEnabled())
      return;
    UpdateGitHubPaths();
    if (!localFolders) {
      Controls();
      return;
    }
    try {
      const auto criteria = Listi::LoadComparisonProfile(SettingsPath("Listi_compare_profile").String());
      ignore->SetText(criteria.ignoreGlob.c_str());
      ignoreDirectories->SetText(criteria.ignoreDirectoryGlob.c_str());
      permissions->SetValue(criteria.comparePermissions ? B_CONTROL_ON : B_CONTROL_OFF);
      modificationTimes->Menu()->ItemAt(static_cast<int>(criteria.modificationTimes) + 1)->SetMarked(true);
      Start(criteria.checksum); // A new read-only comparison; old rows and approvals are discarded.
    } catch (const std::exception &error) {
      summary->SetText(error.what());
    }
  }
  void Controls() {
    const bool idle = !busy && pendingCopy.empty() && pendingSync.empty();
    reviewSync->SetEnabled(idle && SyncAvailable());
    const bool metadata = localFolders && (permissions->Value() == B_CONTROL_ON ||
        SelectedModificationTimes() != Listi::ModificationTimeCheck::Off);
    for (auto b : {hash, browseLeft, browseRight})
      b->SetEnabled(idle);
    quick->SetEnabled(idle && !metadata);
    permissions->SetEnabled(idle && localFolders);
    modificationTimes->SetEnabled(idle && localFolders);
    saveProfile->SetEnabled(idle && localFolders);
    loadProfile->SetEnabled(idle && localFolders);
    saveBaseline->SetEnabled(idle && haveResults && ComparedCriteriaCurrent() &&
                             Listi::BaselineEligible(result));
    project->SetEnabled(idle && localFolders && left->Text()[0] == '/' &&
                        right->Text()[0] == '/' && !*ignore->Text() && !*ignoreDirectories->Text() &&
                        !metadata);
    ignore->SetEnabled(idle && localFolders);
    ignoreDirectories->SetEnabled(idle && localFolders);
    fromRight->SetEnabled(idle && !gitHubPlan);
    left->SetEnabled(idle);
    right->SetEnabled(idle);
    if (!history.hasBaseline)
      conflictsOnly->SetValue(B_CONTROL_OFF);
    conflictsOnly->SetEnabled(idle && haveResults && history.hasBaseline);
    matches->SetEnabled(idle && haveResults && conflictsOnly->Value() == B_CONTROL_OFF);
    cancel->SetEnabled(!idle);
    const bool reviewing = !pendingCopy.empty();
    confirm->SetEnabled(reviewing);
    if (reviewing != showingConfirmation) {
      if (reviewing)
        confirm->Show();
      else
        confirm->Hide();
      showingConfirmation = reviewing;
    }
    EnableCopy();
    EnableInspection();
  }
  void ClearRows() {
    Listi::ClearColumnRows(*rows);
    detail->SetText("");
  }
  void ShowPlanColumn(bool visible) {
    if (planColumn->IsVisible() != visible) {
      planColumn->SetVisible(visible);
      rows->UpdateScrollBars();
    }
  }
  bool ComparedCriteriaCurrent() const {
    return comparedLeft == left->Text() && comparedRight == right->Text() &&
           comparedIgnore == ignore->Text() && comparedIgnoreDirectories == ignoreDirectories->Text() &&
           comparedPermissions == (permissions->Value() == B_CONTROL_ON) &&
           comparedModificationTimes == SelectedModificationTimes();
  }
  void PathsChanged(const char *message = B_TRANSLATE("Folders changed. Run a new comparison for these paths.")) {
    PublishGhosts();
    UpdateGitHubPaths();
    pendingCopy.clear();
    pendingSync.clear();
    updating = false;
    history = {};
    historyColumn->SetVisible(false);
    haveResults = false;
    result = {};
    batch = {};
    ClearRows();
    ShowPlanColumn(false);
    summary->SetText(message);
    Controls();
  }
  void Render() {
    ClearRows();
    ShowPlanColumn(result.HasPlan());
    historyColumn->SetVisible(!history.labels.empty());
    const bool filteringConflicts = history.hasBaseline && conflictsOnly->Value() == B_CONTROL_ON;
    const auto visible =
        Listi::SelectComparisonRows(result, history, matches->Value(), filteringConflicts, 5000);
    for (const auto index : visible.indices)
      rows->AddRow(new Row(result.entries[index], index, history.labels.empty() ? "" : history.labels[index]));
    const auto displayed = visible.indices.size();
    const auto wanted = visible.total;
    std::string text = heading;
    if (!result.complete)
      text += Listi::FillTemplate(B_TRANSLATE("Incomplete: %error%"), {{"%error%", result.error}});
    else if (result.different)
      text += B_TRANSLATE("Differences found.");
    else if (result.HasExclusions())
      text += B_TRANSLATE("No differences found among included entries.");
    else if (result.checksum && result.verified)
      text += B_TRANSLATE("No differences found. File contents match by SHA-256.");
    else if (result.checksum)
      text += B_TRANSLATE("No differences found. No regular file pairs to hash.");
    else
      text += B_TRANSLATE("Names and sizes match. Contents have NOT been checked.");
    text += Listi::FillTemplate(
        B_TRANSLATE("\n%different% different, %verified% SHA-256 matches, "
                    "%sizeOnly% size-only matches, %unverified% unverified. "),
        {{"%different%", std::to_string(result.different)}, {"%verified%", std::to_string(result.verified)},
         {"%sizeOnly%", std::to_string(result.sizeOnly)}, {"%unverified%", std::to_string(result.unverified)}});
    if (filteringConflicts) {
      if (!wanted)
        text += B_TRANSLATE("\nNo two-sided conflicts since the saved baseline.");
      else
        text += Listi::FillTemplate(B_TRANSLATE("\nShowing %shown% of %total% two-sided conflicts."),
                                    {{"%shown%", std::to_string(displayed)}, {"%total%", std::to_string(wanted)}});
    } else if (displayed < wanted)
      text += Listi::FillTemplate(
          B_TRANSLATE("Showing %shown% of %total% rows, prioritizing differences and unverified entries."),
          {{"%shown%", std::to_string(displayed)}, {"%total%", std::to_string(wanted)}});
    else
      text += Listi::FillTemplate(B_TRANSLATE("%count% rows shown."), {{"%count%", std::to_string(displayed)}});
    if (!result.ignoreGlob.empty())
      text += Listi::FillTemplate(B_TRANSLATE("\nExcluded %count% file paths matching %pattern% on either side."),
                                  {{"%count%", std::to_string(result.ignored)},
                                   {"%pattern%", Listi::DisplayPathBytes(result.ignoreGlob)}});
    if (!result.ignoreDirectoryGlob.empty())
      text += Listi::FillTemplate(
          B_TRANSLATE("\nSkipped contents of directories matching %pattern% on either side. "
                      "%count% directory paths excluded."),
          {{"%pattern%", Listi::DisplayPathBytes(result.ignoreDirectoryGlob)},
           {"%count%", std::to_string(result.ignoredDirectories)}});
    if (result.HasExclusions())
      text += B_TRANSLATE("\nBaseline unavailable with exclusions.");
    if (result.comparePermissions)
      text += B_TRANSLATE("\nPermissions checked for regular files with matching SHA-256.");
    if (result.modificationTimes == Listi::ModificationTimeCheck::Exact)
      text += B_TRANSLATE("\nModification times compared exactly as reported.");
    else if (result.modificationTimes != Listi::ModificationTimeCheck::Off)
      text += Listi::FillTemplate(
          result.modificationTimes == Listi::ModificationTimeCheck::OneSecond
              ? B_TRANSLATE("\nIgnoring modification time differences of up to %seconds% second.")
              : B_TRANSLATE("\nIgnoring modification time differences of up to %seconds% seconds."),
          {{"%seconds%", std::to_string(static_cast<int>(result.modificationTimes))}});
    if (result.planScope == Listi::ComparePlanScope::FtpToLocal) {
      if (result.ftpRowsValidated)
        text += B_TRANSLATE("\nSelect verified missing files to download to the local folder. This copy action never replaces existing targets.");
      else if (!result.checksum)
        text += B_TRANSLATE("\nUse Compare with SHA-256 to prepare downloads.");
      else
        text += B_TRANSLATE("\nNo downloads confirmed.");
    } else if (result.planScope == Listi::ComparePlanScope::GitHubToLocal) {
      if (!result.checksum)
        text += B_TRANSLATE("\nRead-only GitHub plan. Use Compare with SHA-256 to prepare downloads.");
      else if (result.complete)
        text += B_TRANSLATE("\nSelect missing GitHub files to download. Review and confirm the local destination before copying.");
      else
        text += B_TRANSLATE("\nIncomplete GitHub plan. No downloads confirmed.");
    } else if (result.projectCopies && result.complete) {
      text += B_TRANSLATE("\nRun Review project copies again to prepare a new plan.");
    } else if (result.HasCopyPlan()) {
      text += result.complete
                  ? std::string(result.rightToLeft
                        ? B_TRANSLATE("\nSelect missing files to copy right to left. This copy action never replaces existing targets.")
                        : B_TRANSLATE("\nSelect missing files to copy left to right. This copy action never replaces existing targets."))
                  : B_TRANSLATE("\nCopy preview incomplete. No copy candidates confirmed.");
    } else if (result.planScope == Listi::ComparePlanScope::Overlapping)
      text += B_TRANSLATE("\nNo copy preview: one folder is inside the other.");
    if (result.complete && std::any_of(result.entries.begin(), result.entries.end(),
                                       [](const auto &entry) { return bool(entry.emptyFolder); }))
      text += B_TRANSLATE("\nSelect verified empty top-level folders to create them without copying metadata.");
    if (result.ghosts && result.ghosts->Current()) text += B_TRANSLATE("\nMissing entries are marked in the destination panel.");
    if (!history.summary.empty()) text += "\n" + history.summary;
    summary->SetText(text.c_str());
  }
  void Start(bool checksum, bool projectCopies = false) {
    if (busy || !pendingCopy.empty() || !pendingSync.empty())
      return;
    picker.reset();
    UpdateGitHubPaths();
    PublishGhosts();
    result = {};
    batch = {};
    history = {};
    historyColumn->SetVisible(false);
    haveResults = false;
    ClearRows();
    ShowPlanColumn(false);
    try {
      Listi::CompareRequest request{left->Text(), right->Text(), checksum};
      request.projectCopies = projectCopies;
      const auto criteria = CurrentCriteria(checksum);
      comparedPermissions = criteria.comparePermissions;
      comparedModificationTimes = criteria.modificationTimes;
      comparedIgnore = criteria.ignoreGlob;
      comparedIgnoreDirectories = criteria.ignoreDirectoryGlob;
      if (localFolders)
        request.SetCriteria(criteria);
      request.collectGhosts = !projectCopies && (leftPane || rightPane);
      request.rightToLeft = fromRight->Value() == B_CONTROL_ON;
      comparedLeft = request.left;
      comparedRight = request.right;
      heading = checksum ? B_TRANSLATE("SHA-256 comparison. ") : B_TRANSLATE("Quick size comparison. ");
      work = std::make_shared<WorkState>();
      const BMessenger target(this);
      BMessage tick(kTick);
      timer = std::make_unique<BMessageRunner>(target, &tick, 500000);
      startThread([state = work, target, request] {
        Listi::TransferControl control;
        control.proceed = [state] { return !state->cancel.load(); };
        control.progress = [state](uint64_t n) { state->bytes += n; };
        Listi::ComparisonHistory reviewed;
        auto compared = Listi::CompareWithBaseline(request, reviewed, control);
        {
          std::lock_guard<std::mutex> lock(state->mutex);
          state->result = std::move(compared);
          state->history = std::move(reviewed);
        }
        target.SendMessage(kDone);
      }).detach();
    } catch (const std::exception &error) {
      timer.reset();
      work.reset();
      Controls();
      summary->SetText((Listi::FillTemplate(B_TRANSLATE("Could not start comparison: %error%"), {{"%error%", error.what()}})).c_str());
      return;
    }
    // The window looper cannot receive kDone until this handler returns.
    // Count only a worker that was actually started.
    busy = true;
    ++activeComparisons;
    Controls();
    summary->SetText((heading + B_TRANSLATE("Reading folders recursively...")).c_str());
  }

  void ReviewProjectCopies() {
    std::string preview = Listi::FillTemplate(
        B_TRANSLATE("Source: %source%\nDestination: %destination%\n"
                    "Existing files are never replaced or deleted. Only the following outputs will be created:"),
        {{"%source%", Listi::DisplayPathBytes(result.Source().canonical)},
         {"%destination%", Listi::DisplayPathBytes(result.Destination().canonical)}});
    std::set<std::string> folders;
    uint64_t logicalBytes = 0;
    bool knownBytes = true;
    std::string omitted;
    for (size_t i = 0; i < result.entries.size(); ++i) {
      const auto &entry = result.entries[i];
      if (entry.copyFile) {
        pendingCopy.push_back(i);
        const auto bytes = result.rightToLeft ? entry.rightBytes : entry.leftBytes;
        if (bytes < 0 || uint64_t(bytes) > std::numeric_limits<uint64_t>::max() - logicalBytes)
          knownBytes = false;
        else
          logicalBytes += uint64_t(bytes);
        preview += "\n" + Listi::DisplayPathBytes(entry.relative) + " → " + Listi::DisplayPathBytes(entry.OutputRelative());
        folders.insert(entry.copyFile->missingFolders.begin(), entry.copyFile->missingFolders.end());
      } else if (entry.plan == Listi::ComparePlan::Review || entry.plan == Listi::ComparePlan::Conflict) {
        omitted += "\n" + Listi::DisplayPathBytes(entry.relative) + ": ";
        if (entry.state == Listi::CompareState::LinkTargetDifferent)
          omitted += StateLabel(entry.state);
        else
          omitted += entry.detail.empty() ? PlanLabel(entry.plan) : Listi::DisplayPathBytes(entry.detail);
      }
    }
    preview += Listi::FillTemplate(
        B_TRANSLATE("\nPlanned output files: %count%. Logical source bytes: %bytes%."),
        {{"%count%", std::to_string(pendingCopy.size())},
         {"%bytes%", knownBytes ? std::to_string(logicalBytes) : std::string(B_TRANSLATE("unknown"))}});
    if (!folders.empty()) preview += B_TRANSLATE("\nNew parent folders:");
    for (const auto &folder : folders) preview += "\n" + Listi::DisplayPathBytes(folder);
    if (!omitted.empty()) preview += B_TRANSLATE("\nNot planned:") + omitted;
    confirm->SetLabel(B_TRANSLATE("Confirm copy"));
    summaryBeforePreview = summary->Text();
    summary->SetText(pendingCopy.empty() ? B_TRANSLATE("No project files are ready to copy.") :
        B_TRANSLATE("Review the project copies below, then choose Confirm copy or Cancel. Nothing has been written."));
    detail->SetText(preview.c_str());
    detail->ScrollTo(0, 0);
  }

  void PreviewUpdate() {
    EnableCopy();
    if (!update->IsEnabled()) return;
    const auto index = static_cast<Row *>(rows->CurrentSelection())->index;
    const auto &row = result.entries[index];
    const auto &source = result.rightToLeft ? row.right : row.left;
    const auto &destination = result.rightToLeft ? row.left : row.right;
    const std::string preview = Listi::FillTemplate(
        B_TRANSLATE("Source: %source%\nDestination: %destination%\n"
                    "Keep a verified backup of the existing destination, then replace only this file. "
                    "No conflicting or missing file will be changed."),
        {{"%source%", Listi::DisplayPathBytes(source)}, {"%destination%", Listi::DisplayPathBytes(destination)}});
    summaryBeforePreview = summary->Text();
    pendingCopy = {index};
    updating = true;
    confirm->SetLabel(B_TRANSLATE("Confirm update"));
    summary->SetText(B_TRANSLATE("Review the one-sided update, then confirm or cancel. Nothing has been written."));
    detail->SetText(preview.c_str());
    detail->ScrollTo(0, 0);
    Controls();
  }

  void ConfirmUpdate() {
    if (!updating || busy || pendingCopy.size() != 1 || !confirm->IsEnabled()) return;
    if (!ComparedCriteriaCurrent() || result.rightToLeft != (fromRight->Value() == B_CONTROL_ON)) {
      PathsChanged(B_TRANSLATE("The comparison changed. Compare again."));
      return;
    }
    const auto index = pendingCopy.front();
    pendingCopy.clear();
    try {
      work = std::make_shared<WorkState>();
      work->result = std::move(result);
      const BMessenger target(this);
      startThread([state = work, target, index, version = history.version] {
        Listi::TransferControl control;
        control.proceed = [state] { return !state->cancel.load(); };
        std::string receipt;
        try {
          receipt = Listi::ApplyComparisonUpdate(state->result, index, version, [&] {
            const auto done = Listi::UpdateComparedFile(state->result, index, control);
            std::string detail;
            for (const auto &entry : done.outcomes) {
              if (!entry.detail.empty()) detail += "\n" + entry.detail;
            }
            if (done.completed != 1 || !done.errors.empty() || done.cancelled) {
              for (const auto &error : done.errors) detail += "\n" + error;
              throw std::runtime_error(std::string(done.cancelled ? "Update cancelled." :
                  "Update did not confirm delivery.") + detail);
            }
            return "Updated: " + Listi::DisplayPathBytes(done.outcomes.at(0).destination) + detail;
          });
        } catch (const std::exception &error) {
          receipt = error.what();
        }
        {
          std::lock_guard<std::mutex> lock(state->mutex);
          state->updateReceipt = std::move(receipt);
        }
        target.SendMessage(kDone);
      }).detach();
    } catch (const std::exception &error) {
      PathsChanged(error.what());
      return;
    }
    busy = true;
    ++activeComparisons;
    Controls();
    summary->SetText(B_TRANSLATE("Backing up and updating the confirmed file."));
  }

  void CopySelection(bool confirmed) {
    if (busy || !haveResults || !result.CanCopy() || !(confirmed ? confirm : copy)->IsEnabled())
      return;
    if (!ComparedCriteriaCurrent() ||
        result.rightToLeft != (fromRight->Value() == B_CONTROL_ON)) {
      PathsChanged(B_TRANSLATE("Comparison criteria changed. Run a new comparison."));
      return;
    }
    std::vector<size_t> selected;
    if (!confirmed) {
      std::set<std::string> folders;
      bool createsEmptyFolders = false;
      for (int32 i = 0; i < rows->CountRows(); ++i) {
        auto *row = static_cast<Row *>(rows->RowAt(i));
        const auto &entry = result.entries[row->index];
        if (!row->IsSelected() || (!entry.copyFile && !entry.emptyFolder) || !entry.copyOutcome.empty())
          continue;
        selected.push_back(row->index);
        createsEmptyFolders |= bool(entry.emptyFolder);
        if (entry.copyFile)
          for (const auto &folder : entry.copyFile->missingFolders)
            if (!batch.createdFolders.count(folder))
              folders.insert(folder);
      }
      if (selected.empty())
        return;
      if (createsEmptyFolders || !folders.empty() || result.rightToLeft ||
          !result.zipVersion.empty() || result.ftpRowsValidated ||
          result.planScope == Listi::ComparePlanScope::GitHubToLocal) {
        std::string preview = Listi::FillTemplate(
            B_TRANSLATE("Source: %source%\nDestination: %destination%"),
            {{"%source%", Listi::DisplayPathBytes(result.Source().canonical)},
             {"%destination%", Listi::DisplayPathBytes(result.Destination().canonical)}});
        if (!folders.empty())
          preview += result.rightToLeft ? B_TRANSLATE("\nNew folders on the left:") : B_TRANSLATE("\nNew folders on the right:");
        for (const auto &folder : folders)
          preview += "\n" + Listi::DisplayPathBytes(Listi::Join(result.Destination().canonical, folder));
        std::string files, emptyFolders;
        for (const auto index : selected) {
          const auto &entry = result.entries[index];
          auto &section = entry.emptyFolder ? emptyFolders : files;
          section += "\n" + Listi::DisplayPathBytes(entry.relative);
        }
        if (!files.empty())
          preview += B_TRANSLATE("\n\nSelected files to copy:") + files;
        if (!emptyFolders.empty())
          preview += B_TRANSLATE("\n\nEmpty folders to create (default permissions):") + emptyFolders;
        confirm->SetLabel(!createsEmptyFolders ? B_TRANSLATE("Confirm copy")
                         : files.empty() ? B_TRANSLATE("Confirm creation") : B_TRANSLATE("Confirm copies and creation"));
        pendingCopy = std::move(selected);
        summaryBeforePreview = summary->Text();
        summary->SetText(createsEmptyFolders
            ? B_TRANSLATE("Review the selected changes, then confirm or cancel. Nothing has been written.")
            : B_TRANSLATE("Review the folders and files below, then choose Confirm copy or Cancel. Nothing has been written."));
        detail->SetText(preview.c_str());
        detail->ScrollTo(0, 0);
        Controls();
        return;
      }
    } else
      selected.swap(pendingCopy);
    const bool createsFolders = std::any_of(selected.begin(), selected.end(),
        [&](size_t index) { return bool(result.entries[index].emptyFolder); });
    try {
      work.reset();
      work = std::make_shared<WorkState>();
      work->result = std::move(result);
      work->batch = std::move(batch);
      const BMessenger target(this);
      startThread([state = work, selected = std::move(selected), target] {
        Listi::TransferControl control;
        control.proceed = [state] { return !state->cancel.load(); };
        {
          std::lock_guard<std::mutex> lock(state->mutex);
          for (size_t index : selected) {
            auto &entry = state->result.entries[index];
            entry.copyOutcome = entry.emptyFolder
                ? Listi::CreateComparedEmptyFolder(state->result, index, control)
                : Listi::CopyComparedFile(state->result, index, control, &state->batch);
            entry.copyFile.reset();
            entry.emptyFolder.reset();
          }
        }
        target.SendMessage(kDone);
      }).detach();
    } catch (const std::exception &error) {
      if (work) {
        result = std::move(work->result);
        batch = std::move(work->batch);
      }
      work.reset();
      summary->SetText(error.what());
      Controls();
      return;
    }
    copying = busy = true;
    ++activeComparisons;
    Controls();
    detail->SetText("");
    summary->SetText(createsFolders
        ? B_TRANSLATE("Applying selected copies and folder creations. Existing targets are not replaced.")
        : B_TRANSLATE("Copying selected files. Existing targets are not replaced."));
  }

public:
  CompareWindow(const std::string &a, const std::string &b, CompareThreadFactory factory,
                Listi::GhostPublisher leftTarget = {}, Listi::GhostPublisher rightTarget = {})
      : BWindow(BRect(100, 100, 1160, 690), B_TRANSLATE("Listi: Compare folders"),
                B_TITLED_WINDOW, B_AUTO_UPDATE_SIZE_LIMITS), startThread(factory),
                  leftPane(std::move(leftTarget)), rightPane(std::move(rightTarget)) {
    left = new BTextControl("compare left", B_TRANSLATE("Left folder:"), a.c_str(), nullptr);
    right =
        new BTextControl("compare right", B_TRANSLATE("Right folder:"), b.c_str(), nullptr);
    left->SetModificationMessage(new BMessage(kPathsChanged));
    right->SetModificationMessage(new BMessage(kPathsChanged));
    ignore = new BTextControl("compare ignore glob", B_TRANSLATE("Exclude filename glob (local files):"),
                              "", nullptr);
    ignore->SetModificationMessage(new BMessage(kIgnoreChanged));
    ignore->SetTarget(this);
    ignoreDirectories = new BTextControl("compare ignore directory glob",
                                         B_TRANSLATE("Exclude directory glob (local folders):"), "", nullptr);
    ignoreDirectories->SetModificationMessage(new BMessage(kIgnoreChanged));
    ignoreDirectories->SetTarget(this);
    auto lm = new BMessage(kBrowse);
    lm->AddBool("right", false);
    auto rm = new BMessage(kBrowse);
    rm->AddBool("right", true);
    browseLeft = new BButton(B_TRANSLATE("Choose..."), lm);
    browseRight = new BButton(B_TRANSLATE("Choose..."), rm);
    reviewSync = new BButton("review two-way sync", B_TRANSLATE("Review two-way sync…"), new BMessage(kReviewSync));
    reviewSync->SetToolTip(B_TRANSLATE("Save a baseline for a local folder pair, then compare with SHA-256 again to review both directions."));
    update = new BButton("update one-sided", B_TRANSLATE("Update selected file…"), new BMessage(kUpdateSelected));
    copy = new BButton("copy selected candidates", B_TRANSLATE("Copy selected left to right"), new BMessage(kCopySelected));
    inspectText = new BButton("inspect text difference", B_TRANSLATE("Inspect first text difference…"), new BMessage(kInspectTextDifference));
    inspectBytes = new BButton("inspect byte difference", B_TRANSLATE("Inspect first byte difference…"), new BMessage(kInspectByteDifference));
    inspectBytes->SetToolTip(B_TRANSLATE("Compare raw bytes without interpreting the file as text."));
    fromRight = new BCheckBox("compare direction", B_TRANSLATE("Copy from right to left"), new BMessage(kDirection));
    permissions = new BCheckBox("compare permissions", B_TRANSLATE("Compare file permissions (local SHA-256)"),
                                new BMessage(kPermissionsChanged));
    auto timeMenu = new BPopUpMenu("Modification time", true, true);
    const char *timeLabels[] = {B_TRANSLATE("Do not compare"), B_TRANSLATE("Exact observed time"),
                                 B_TRANSLATE("Allow up to 1 second"), B_TRANSLATE("Allow up to 2 seconds")};
    for (int index = 0; index < 4; ++index) {
      auto action = new BMessage(kTimeChanged);
      action->AddInt32("seconds", index - 1);
      timeMenu->AddItem(new BMenuItem(timeLabels[index], action));
    }
    timeMenu->ItemAt(0)->SetMarked(true);
    timeMenu->SetTargetForItems(this);
    modificationTimes = new BMenuField("compare modification time",
                                       B_TRANSLATE("Modified time (local SHA-256):"), timeMenu);
    confirm = new BButton("confirm compared copy", B_TRANSLATE("Confirm copy"), new BMessage(kConfirmCopy));
    quick = new BButton("compare by size", B_TRANSLATE("Compare names and sizes"), new BMessage(kQuick));
    project = new BButton("review project copies", B_TRANSLATE("Review project copies…"), new BMessage(kProject));
    hash = new BButton("compare by hash", B_TRANSLATE("Compare with SHA-256"), new BMessage(kHash));
    saveBaseline = new BButton("save comparison baseline", B_TRANSLATE("Save baseline for this pair"), new BMessage(kSaveBaseline));
    saveProfile = new BButton("save comparison profile", B_TRANSLATE("Save profile…"), new BMessage(kSaveProfile));
    loadProfile = new BButton("load comparison profile", B_TRANSLATE("Load profile and compare"), new BMessage(kLoadProfile));
    cancel = new BButton("compare cancel", B_TRANSLATE("Cancel"), new BMessage(kCancel));
    matches = new BCheckBox(B_TRANSLATE("Show matching entries"), new BMessage(kFilter));
    matches->SetName("compare show matches");
    conflictsOnly = new BCheckBox("compare conflicts only", B_TRANSLATE("Only two-sided conflicts"), new BMessage(kFilter));
    conflictsOnly->SetToolTip(B_TRANSLATE("Show files that changed on both sides and still differ. Requires a saved baseline and a complete local SHA-256 comparison."));
    rows = new Listi::AdaptiveColumnList("folder comparison results",
                               B_WILL_DRAW | B_NAVIGABLE, B_FANCY_BORDER);
    rows->AddColumn(
        new BStringColumn(B_TRANSLATE("Relative path"), 280, 120, 2000, B_TRUNCATE_MIDDLE),
        0);
    historyColumn = new BStringColumn(B_TRANSLATE("Since baseline"), 260, 110, 550, B_TRUNCATE_END);
    rows->AddColumn(historyColumn, 5);
    historyColumn->SetVisible(false);
    rows->AddColumn(new BStringColumn(B_TRANSLATE("Result"), 240, 120, 1000, B_TRUNCATE_END),
                    1);
    rows->AddColumn(new ByteColumn(B_TRANSLATE("Left bytes")), 2);
    rows->AddColumn(new ByteColumn(B_TRANSLATE("Right bytes")), 3);
    planColumn = new BStringColumn(B_TRANSLATE("Copy plan"), 180, 120, 400,
                                   B_TRUNCATE_END);
    rows->AddColumn(planColumn, 4);
    planColumn->SetVisible(false);
    rows->SetSelectionMode(B_MULTIPLE_SELECTION_LIST);
    rows->SetSelectionMessage(new BMessage(kSelected));
    rows->SetTarget(this);
    rows->SetExplicitMinSize(BSize(760, 180));
    summary = Text("compare summary", 90);
    summary->SetText(
        B_TRANSLATE("Compare recursively without changing either folder. Quick mode checks "
                    "sizes only; SHA-256 also reads file contents. Local-to-local and ZIP-to-local "
                    "comparisons also show a one-way copy preview. Use SHA-256 for selected FTP downloads."));
    detail = Text("compare detail", 85);
    auto scroll =
        new Listi::AdaptiveScrollView("compare detail scroll", detail, false);
    BLayoutBuilder::Group<>(this, B_VERTICAL, 8)
        .SetInsets(10)
        .AddGroup(B_HORIZONTAL, 8)
        .Add(left)
        .Add(browseLeft)
        .End()
        .AddGroup(B_HORIZONTAL, 8)
        .Add(right)
        .Add(browseRight)
        .End()
        .Add(ignore)
        .Add(ignoreDirectories)
        .AddGroup(B_HORIZONTAL, 8)
        .Add(permissions)
        .Add(modificationTimes)
        .AddGlue()
        .End()
        .AddGroup(B_HORIZONTAL, 8)
        .Add(fromRight)
        .Add(quick)
        .Add(hash)
        .Add(reviewSync)
        .AddGlue()
        .Add(cancel)
        .End()
        .Add(summary)
        .Add(rows)
        .AddGroup(B_HORIZONTAL, 8)
        .Add(matches)
        .Add(conflictsOnly)
        .AddGlue()
        .Add(saveProfile)
        .Add(loadProfile)
        .Add(saveBaseline)
        .End()
        .Add(scroll)
        .Add(new BStringView("compare scope",
                             B_TRANSLATE("Read-only comparison. Includes subfolders "
                                         "and listed hidden files; links are not followed. "
                                         "BFS attributes and ownership are not compared.")))
        .AddGroup(B_HORIZONTAL, 8)
        .Add(inspectText)
        .Add(inspectBytes)
        .AddGlue()
        .Add(update)
        .Add(project)
        .Add(copy)
        .Add(confirm)
        .Add(new BButton(B_TRANSLATE("Close"), new BMessage(B_QUIT_REQUESTED)))
        .End();
    AddShortcut('W', B_COMMAND_KEY, new BMessage(B_QUIT_REQUESTED));
    AddShortcut(B_ESCAPE, B_NO_COMMAND_KEY, new BMessage(B_QUIT_REQUESTED));
    GetLayout()->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNLIMITED));
    confirm->Hide();
    UpdateGitHubPaths();
    Controls();
    Show();
  }
  ~CompareWindow() override {
    if (busy)
      --activeComparisons;
    if (work)
      work->cancel = true;
    timer.reset();
  }
  bool QuitRequested() override {
    if (busy) {
      closing = true;
      work->cancel = true;
      summary->SetText(B_TRANSLATE("Stopping before closing..."));
      return false;
    }
    return true;
  }
  void MessageReceived(BMessage *m) override {
    // The dialog is independent of the panels. Drop private paths and rows
    // on logout even when the comparison has already finished or is idle.
    if (!closing && accountWatch && (watchedLogout != Listi::gitHubLastLogout.load() ||
        watchedPurge != Listi::GitHubObservations::privatePurge.load())) {
      lostGitHubAccess = watchedPurge != Listi::GitHubObservations::privatePurge.load();
      closing = true;
      Hide();
      if (busy) work->cancel = true;
      else PostMessage(B_QUIT_REQUESTED);
    }
    // The subset window owns the only active preview. Ignore any queued
    // comparison commands until it has returned its choices or cancelled.
    if (!pendingSync.empty() && m->what != Listi::kSyncReviewClosed &&
        m->what != B_QUIT_REQUESTED) {
      BWindow::MessageReceived(m);
      return;
    }
    if (closing && m->what != kDone && m->what != B_QUIT_REQUESTED)
      return;
    switch (m->what) {
    case kDirection:
      if (!busy && pendingCopy.empty()) {
        PathsChanged();
        summary->SetText(B_TRANSLATE("Copy direction changed. Run a comparison to prepare the new plan."));
      }
      return;
    case kPathsChanged:
      if (!busy)
        PathsChanged();
      return;
    case kIgnoreChanged:
      if (!busy && (!haveResults || !ComparedCriteriaCurrent()))
        PathsChanged(B_TRANSLATE("Exclusions changed. Run a new comparison."));
      return;
    case kPermissionsChanged:
      if (!busy && (!haveResults || !ComparedCriteriaCurrent()))
        PathsChanged(B_TRANSLATE("Permission comparison changed. Run a new comparison."));
      return;
    case kTimeChanged:
      if (!busy && (!haveResults || !ComparedCriteriaCurrent()))
        PathsChanged(B_TRANSLATE("Modification time comparison changed. Run a new comparison."));
      return;
    case kReviewSync:
      ReviewSync();
      return;
    case Listi::kSyncReviewClosed:
      FinishSyncReview(*m);
      return;
    case kUpdateSelected:
      PreviewUpdate();
      return;
    case kCopySelected:
      CopySelection(false);
      return;
    case kInspectTextDifference:
      InspectSelection(Listi::CompareInspection::Text);
      return;
    case kInspectByteDifference:
      InspectSelection(Listi::CompareInspection::Bytes);
      return;
    case kConfirmCopy:
      if (updating) ConfirmUpdate();
      else CopySelection(true);
      return;
    case kSaveProfile:
      SaveProfile();
      return;
    case kLoadProfile:
      LoadProfile();
      return;
    case kSaveBaseline:
      if (saveBaseline->IsEnabled() && ComparedCriteriaCurrent()) {
        try {
          auto savedVersion = Listi::SaveComparisonBaseline(result, history.version);
          history = {};
          history.version = std::move(savedVersion);
          history.summary = B_TRANSLATE("Saved the baseline for this folder pair. Compare with SHA-256 again to see changes.");
          Render();
          Controls();
        } catch (const std::exception &error) {
          summary->SetText(error.what());
        }
      }
      return;
    case kQuick:
      if (quick->IsEnabled()) Start(false);
      return;
    case kProject:
      if (project->IsEnabled()) Start(true, true);
      return;
    case kHash:
      Start(true);
      return;
    case kCancel:
      if (work && busy) {
        work->cancel = true;
        if (inspecting)
          detail->SetText(B_TRANSLATE("Cancelling file inspection…"));
        else
          summary->SetText(copying || syncing ? B_TRANSLATE("Stopping. Completed items are retained.")
                                   : B_TRANSLATE("Cancelling. Partial results will not be marked complete."));
      } else if (!pendingCopy.empty()) {
        pendingCopy.clear();
        updating = false;
        summary->SetText(summaryBeforePreview.c_str());
        Controls();
        PostMessage(kSelected);
      }
      return;
    case kTick:
      if (busy && !copying && !syncing && !inspecting && !work->cancel) {
        std::string s = heading + Listi::FillTemplate(
            B_TRANSLATE("Scanning/checking, %bytes% bytes read. No files are changed."),
            {{"%bytes%", std::to_string(work->bytes.load())}});
        summary->SetText(s.c_str());
      }
      return;
    case kDone:
      if (work && busy) {
        std::lock_guard<std::mutex> lock(work->mutex);
        result = std::move(work->result);
        batch = std::move(work->batch);
        haveResults = true;
        busy = false;
        --activeComparisons;
        timer.reset();
        std::string report;
        if (copying) {
          size_t copied = 0, created = 0, other = 0;
          bool folderActions = false;
          for (const auto &entry : result.entries) {
            if (entry.copyOutcome.empty()) continue;
            folderActions |= entry.plan == Listi::ComparePlan::CreateEmptyFolder;
            if (entry.copyOutcome.rfind("Copied:", 0) == 0) ++copied;
            else if (entry.copyOutcome.rfind("Created empty folder:", 0) == 0) ++created;
            else ++other;
          }
          const char *reportText = !folderActions
              ? B_TRANSLATE("%copied% copied, %other% not confirmed copied in this plan.")
              : created == 1
                    ? B_TRANSLATE("%copied% copied, %created% empty folder created, %other% not confirmed in this plan.")
                    : B_TRANSLATE("%copied% copied, %created% empty folders created, %other% not confirmed in this plan.");
          report = Listi::FillTemplate(reportText, {{"%copied%", std::to_string(copied)},
                                                    {"%created%", std::to_string(created)},
                                                    {"%other%", std::to_string(other)}});
        }
        if (closing) {
          if (syncing) PostMainWindowNotice(work->syncReceipt.c_str());
          if (updating && !work->updateReceipt.empty())
            PostMainWindowNotice(work->updateReceipt.c_str());
          if (copying && lostGitHubAccess)
            PostMainWindowNotice(Listi::FillTemplate(B_TRANSLATE("GitHub access changed. %report%"), {{"%report%", report}}).c_str());
          PostMessage(B_QUIT_REQUESTED);
          return;
        }
        if (syncing) {
          syncing = false;
          PathsChanged(B_TRANSLATE("Sync finished. See each row below. Compare again for current results."));
          detail->SetText(work->syncReceipt.c_str());
          detail->ScrollTo(0, 0);
          return;
        }
        if (updating) {
          const auto receipt = work->updateReceipt;
          PathsChanged(receipt.rfind("Updated:", 0) == 0 ? B_TRANSLATE("File updated. Compare again for current results.")
                                                         : B_TRANSLATE("Update not confirmed. Compare again before retrying."));
          detail->SetText(receipt.c_str());
          detail->ScrollTo(0, 0);
          return;
        }
        if (inspecting) {
          inspecting = false;
          if (!ComparedCriteriaCurrent()) {
            PathsChanged(B_TRANSLATE("Comparison criteria changed. Run a new comparison."));
            return;
          }
          auto *row = static_cast<Row *>(rows->CurrentSelection());
          if (row && row->index == work->inspectedRow && !rows->CurrentSelection(row)) {
            const auto text = Listi::DisplayPathBytes(result.entries[row->index].relative) + "\n" +
                              (work->cancel.load() ? B_TRANSLATE("File inspection cancelled.") : work->inspection);
            detail->SetText(text.c_str());
            detail->ScrollTo(0, 0);
          } else {
            PostMessage(kSelected);
          }
          Controls();
          return;
        }
        if (!copying && !ComparedCriteriaCurrent()) {
          PathsChanged(B_TRANSLATE("Comparison criteria changed. Run a new comparison."));
          return;
        }
        if (!copying) {
          history = std::move(work->history);
          PublishGhosts(&result);
        }
        Render();
        if (!copying && result.projectCopies && result.CanCopy()) ReviewProjectCopies();
        if (copying) {
          summary->SetText(Listi::FillTemplate(B_TRANSLATE("%report% Select a row for its outcome."), {{"%report%", report}}).c_str());
          copying = false;
        }
        Controls();
      }
      return;
    case kFilter:
      if (!busy && pendingCopy.empty() && haveResults) {
        Render();
        Controls();
      }
      return;
    case kSelected: {
      if (!haveResults || busy || !pendingCopy.empty())
        return;
      EnableCopy();
      EnableInspection();
      auto row = static_cast<Row *>(rows->CurrentSelection());
      if (!row || row->index >= result.entries.size()) {
        if (!result.projectCopies) detail->SetText("");
        return;
      }
      auto &e = result.entries[row->index];
      std::string leftPath = e.left, rightPath = e.right;
      if (e.plan == Listi::ComparePlan::CopyFile || e.plan == Listi::ComparePlan::CreateEmptyFolder)
        (result.rightToLeft ? leftPath : rightPath) = Listi::Join(result.Destination().path, e.relative);
      std::string s = Listi::DisplayPathBytes(e.relative) +
          Listi::FillTemplate(B_TRANSLATE("\nLeft: %path%\nRight: %other%"),
                              {{"%path%", Listi::DisplayPathBytes(leftPath)}, {"%other%", Listi::DisplayPathBytes(rightPath)}});
      if (e.plan != Listi::ComparePlan::None)
        s += Listi::FillTemplate(result.rightToLeft ? B_TRANSLATE("\nRight to left plan: %plan%")
                                                    : B_TRANSLATE("\nLeft to right plan: %plan%"),
                                 {{"%plan%", PlanLabel(e.plan)}});
      if (!history.labels.empty()) s += Listi::FillTemplate(B_TRANSLATE("\nSince saved baseline: %label%"), {{"%label%", history.labels[row->index]}});
      if (!e.copyOutcome.empty()) s += "\n" + e.copyOutcome;
      if (e.copyFile) {
        std::string folders;
        for (const auto &folder : e.copyFile->missingFolders)
          if (!batch.createdFolders.count(folder))
            folders += "\n" + Listi::DisplayPathBytes(folder);
        if (!folders.empty())
          s += (result.rightToLeft ? B_TRANSLATE("\nRequires new folders on the left:") : B_TRANSLATE("\nRequires new folders on the right:")) + folders;
      }
      if (!e.detail.empty())
        s += "\n" + e.detail;
      if (!e.leftHash.empty())
        s += Listi::FillTemplate(B_TRANSLATE("\nLeft SHA-256: %hash%"), {{"%hash%", e.leftHash}});
      if (!e.rightHash.empty())
        s += Listi::FillTemplate(B_TRANSLATE("\nRight SHA-256: %hash%"), {{"%hash%", e.rightHash}});
      detail->SetText(s.c_str());
      return;
    }
    case kBrowse: {
      if (busy || !pendingCopy.empty())
        return;
      bool isRight = m->GetBool("right", false);
      BMessage chosen(kChosen);
      chosen.AddBool("right", isRight);
      BMessenger target(this);
      entry_ref directory;
      const char *path = isRight ? right->Text() : left->Text();
      if (get_ref_for_path(path, &directory) != B_OK)
        get_ref_for_path("/boot/home", &directory);
      picker = std::make_unique<BFilePanel>(B_OPEN_PANEL, &target, &directory,
                                            B_DIRECTORY_NODE, false, &chosen);
      picker->Window()->SetTitle(isRight ? B_TRANSLATE("Listi: Choose right folder")
                                         : B_TRANSLATE("Listi: Choose left folder"));
      picker->Show();
      return;
    }
    case kChosen: {
      if (busy || !pendingCopy.empty())
        return;
      entry_ref ref;
      if (m->FindRef("refs", &ref) == B_OK) {
        BPath path(&ref);
        if (path.InitCheck() == B_OK) {
          (m->GetBool("right", false) ? right : left)->SetText(path.Path());
          PathsChanged();
        }
      }
      return;
    }
    }
    BWindow::MessageReceived(m);
  }
};
} // namespace
bool FolderCompareBusy() { return activeComparisons.load() != 0; }

BWindow *OpenFolderCompare(const std::string &left, const std::string &right,
                           CompareThreadFactory startThread) {
  return new CompareWindow(left, right, startThread);
}
BWindow *OpenFolderCompare(const std::string &left, const std::string &right) {
  return OpenFolderCompare(left, right, [](std::function<void()> task) {
    return std::thread(std::move(task));
  });
}
BWindow *OpenPanelFolderCompare(const std::string &left, const std::string &right,
                                Listi::GhostPublisher leftPane, Listi::GhostPublisher rightPane) {
  return new CompareWindow(left, right, [](std::function<void()> task) {
    return std::thread(std::move(task));
  }, std::move(leftPane), std::move(rightPane));
}
