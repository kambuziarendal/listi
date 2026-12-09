#include "FileClipboard.h"
#include <Alert.h>
// SPDX-License-Identifier: MIT
#include "ChecksumManifestWindow.h"
#include "AdaptiveColumnList.h"
#include "ChecksumManifest.h"
#include "JobReportStore.h"
#include "ColumnRows.h"
#include "Common.h"
#include "FileParts.h"
#include "FilePartCount.h"
#include "Pane.h"
#include "VirtualFile.h"
#include <Button.h>
#include <CheckBox.h>
#include <ColumnTypes.h>
#include <Directory.h>
#include <FilePanel.h>
#include <LayoutBuilder.h>
#include <Path.h>
#include <StringView.h>
#include <TextControl.h>
#include <Window.h>
#include <algorithm>
#include <atomic>
#include <charconv>
#include <memory>
#include <limits>
#include <string_view>
#include <thread>
#include <Catalog.h>

#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "ChecksumManifestWindow"


namespace Listi {
namespace {
constexpr uint32 kReceipt = 'msrc', kPartPlan = 'mspp', kFilterResults = 'msfr', kCopyExceptions = 'msce';
constexpr uint32 kRun = 'msgo', kDone = 'msdn', kStop = 'msst', kBrowse = 'msbr', kEdited = 'msed';
std::atomic<int> active{0};

uint64_t ParsePartSize(std::string_view input) {
  if (input.empty()) return 0;
  uint64_t amount = 0;
  const auto end = input.data() + input.size();
  const auto parsed = std::from_chars(input.data(), end, amount);
  if (parsed.ec != std::errc() || !amount) return 0;
  auto suffix = input.substr(parsed.ptr - input.data());
  suffix.remove_prefix(std::min(suffix.size(), suffix.find_first_not_of(" \t")));
  uint64_t unit = 1;
  if (suffix == "KiB") unit = 1024;
  else if (suffix == "MiB") unit = 1024 * 1024;
  else if (!suffix.empty() && suffix != "B") return 0;
  return amount <= std::numeric_limits<uint64_t>::max() / unit ? amount * unit : 0;
}

const char *ResultName(ChecksumStatus status) {
  switch (status) {
  case ChecksumStatus::Match: return B_TRANSLATE("Match");
  case ChecksumStatus::Changed: return B_TRANSLATE("Changed");
  case ChecksumStatus::Missing: return B_TRANSLATE("Missing");
  case ChecksumStatus::Unreadable: return B_TRANSLATE("Unreadable");
  }
  return B_TRANSLATE("Unknown");
}

std::string DisplayName(const std::string &name) {
  static constexpr char hex[] = "0123456789ABCDEF";
  std::string out;
  for (unsigned char c : name) {
    switch (c) {
    case '\\': out += "\\\\"; break;
    case '\n': out += "\\n"; break;
    case '\r': out += "\\r"; break;
    case '\t': out += "\\t"; break;
    default:
      if (c < 32 || c == 127) {
        out += "\\x";
        out += hex[c >> 4];
        out += hex[c & 15];
      } else out += char(c);
    }
  }
  return out;
}

bool CreatingManifest(uint32 action) {
  return action == kCreateChecksumManifest || action == kCreateSfvManifest;
}
bool VerifyingManifest(uint32 action) {
  return action == kVerifyChecksumManifest || action == kVerifySfvManifest;
}
ChecksumFormat FormatFor(uint32 action) {
  return action == kCreateSfvManifest || action == kVerifySfvManifest
      ? ChecksumFormat::Sfv : ChecksumFormat::Sha256;
}

const char *TitleFor(uint32 action) {
  switch (action) {
  case kReceipt: return B_TRANSLATE("Save copy receipt");
  case kCreateChecksumManifest: return B_TRANSLATE("Create SHA-256 manifest");
  case kVerifyChecksumManifest: return B_TRANSLATE("Verify SHA-256 manifest");
  case kCreateSfvManifest: return B_TRANSLATE("Create SFV manifest");
  case kVerifySfvManifest: return B_TRANSLATE("Verify SFV manifest");
  case kSplitFile: return B_TRANSLATE("Split file");
  case kCombineParts: return B_TRANSLATE("Combine file parts");
  default: throw std::runtime_error("Unknown file action.");
  }
}

class ManifestWindow : public BWindow {
  const uint32 action;
  const bool hasDestination;
  size_t partCount = 0;
  const int64_t listedSize;
  BStringView *partPlan = nullptr;
  void UpdatePartPlan() {
    const auto size = ParsePartSize(partSize->Text());
    if (!size)
      partPlan->SetText(B_TRANSLATE("Enter a positive whole part size in B, KiB or MiB."));
    else if (listedSize < 0)
      partPlan->SetText(B_TRANSLATE("Part count unknown: no listed source size."));
    else {
      const auto count = CountFileParts(listedSize, size);
      const auto text = count > MaxParts
          ? "Too many parts. Use at least " + std::to_string(CountFileParts(listedSize, MaxParts)) + " bytes per part."
          : "Based on listed size: " + std::to_string(count) + " numbered part(s), plus the manifest.";
      partPlan->SetText(text.c_str());
    }
  }
  BTextControl *partSize = nullptr;
  const std::vector<std::string> sources;
  const std::map<std::string, NodeIdentity> identities;
  BTextControl *path;
  BButton *run, *cancel, *browse = nullptr;
  BStringView *summary;
  BCheckBox *hideMatches = nullptr;
  BButton *copyExceptions = nullptr;
  BColumnListView *table = nullptr;
  std::unique_ptr<BFilePanel> picker;
  std::thread worker;
  std::atomic<bool> stopped{false};
  std::vector<ChecksumRow> rows;
  ContentCoverage coverage;
  std::string error;
  std::shared_ptr<const JobReportStore> report;
  ReceiptResult receipt;
  bool closing = false;

  void Controls(bool enabled) {
    run->SetEnabled(enabled);
    if (partSize) partSize->SetEnabled(enabled);
    cancel->SetEnabled(!enabled);
    if (browse) {
      browse->SetEnabled(enabled);
      path->SetEnabled(enabled);
    }
  }
  void Start(const std::string &manifest, NodeIdentity expectedFolder = {}) {
    if (worker.joinable()) return;
    if (manifest.empty() || manifest.front() != '/') {
      summary->SetText(B_TRANSLATE("Enter the full local path."));
      return;
    }
    uint64_t bytesPerPart = 0;
    if (partSize) {
      bytesPerPart = ParsePartSize(partSize->Text());
      if (!bytesPerPart) {
        summary->SetText(B_TRANSLATE("Enter a positive whole part size in B, KiB or MiB."));
        return;
      }
    }
    if (hideMatches) hideMatches->SetEnabled(false);
    if (copyExceptions) copyExceptions->SetEnabled(false);
    if (table) ClearColumnRows(*table);
    rows.clear();
    error.clear();
    stopped = false;
    try {
      worker = std::thread([this, manifest, expectedFolder, bytesPerPart, target = BMessenger(this)] {
        try {
          TransferControl control;
          control.proceed = [this] { return !stopped.load(); };
          switch (action) {
          case kReceipt:
            receipt = SaveCopyReceipt(manifest, *report, control, expectedFolder);
            break;
          case kCreateSfvManifest:
          case kCreateChecksumManifest:
            CreateChecksumManifest(manifest, sources, identities, control, expectedFolder, FormatFor(action));
            break;
          case kVerifySfvManifest:
          case kVerifyChecksumManifest:
            rows = VerifyChecksumManifest(manifest, control, identities.at(manifest), FormatFor(action), &coverage);
            break;
          case kSplitFile:
            partCount = SplitFile(sources.front(), manifest, bytesPerPart,
                                  identities.at(sources.front()), control, expectedFolder);
            break;
          case kCombineParts:
            CombineFileParts(sources.front(), manifest, identities.at(sources.front()),
                             control, expectedFolder);
            break;
          }
        } catch (const Cancelled &) {
          error = "Cancelled.";
        } catch (const std::exception &failure) {
          error = failure.what();
        }
        target.SendMessage(kDone);
      });
      ++active;
      Controls(false);
      if (action == kSplitFile) summary->SetText(B_TRANSLATE("Writing and hashing parts…"));
      else if (action == kCombineParts) summary->SetText(B_TRANSLATE("Combining and verifying parts…"));
      else summary->SetText(hasDestination ? B_TRANSLATE("Hashing selected files…") : B_TRANSLATE("Checking manifest entries…"));
    } catch (const std::exception &failure) {
      summary->SetText(failure.what());
    }
  }
  void RenderVerification() {
    ClearColumnRows(*table);
    size_t matches = 0;
    for (const auto &result : rows) {
      matches += result.status == ChecksumStatus::Match;
      if (hideMatches->Value() == B_CONTROL_ON && result.status == ChecksumStatus::Match) continue;
      auto *row = new BRow;
      row->SetField(new BStringField(DisplayName(result.name).c_str()), 0);
      row->SetField(new BStringField(ResultName(result.status)), 1);
      row->SetField(new BStringField(DisplayName(result.detail).c_str()), 2);
      table->AddRow(row);
    }
    copyExceptions->SetEnabled(matches < rows.size());
    std::string text = !rows.empty() && matches == rows.size()
        ? "Verified: all " + std::to_string(matches) + " entries match."
        : "Not verified: " + std::to_string(matches) + " of " +
          std::to_string(rows.size()) + " entries match.";
      if (coverage.requested && coverage.requested < rows.size())
        text += " Distinct SHA-256 contents found: " + std::to_string(coverage.found) + " of "
            + std::to_string(coverage.requested) + ".";
    summary->SetText(text.c_str());
  }
  void Finish() {
    if (!worker.joinable()) return;
    worker.join();
    --active;
    Controls(true);
    if (!error.empty()) {
      const std::string prefix = hasDestination ? "Creation did not complete: " : "Verification incomplete: ";
      summary->SetText((prefix + error).c_str());
    } else if (action == kSplitFile) {
      summary->SetText(("Saved " + std::to_string(partCount) + " parts and manifest.listi-parts.").c_str());
    } else if (action == kCombineParts) {
      summary->SetText(B_TRANSLATE("Saved new file. Combined SHA-256 matches the original."));
    } else if (action == kReceipt) {
      std::string note = receipt.saved ? "Saved receipt for " + std::to_string(receipt.saved) + " files."
                                       : "No verifiable deliveries; no receipt saved.";
      note += " Omitted report entries: " + std::to_string(receipt.omitted) + ".";
      if (receipt.omitted > receipt.examples.size()) note += " Showing the first 100.";
      summary->SetText(note.c_str());
      for (const auto &entry : receipt.examples) {
        auto *row = new BRow;
        row->SetField(new BStringField(DisplayName(entry.name).c_str()), 0);
        row->SetField(new BStringField("Omitted"), 1);
        row->SetField(new BStringField(DisplayName(entry.detail).c_str()), 2);
        table->AddRow(row);
      }
    } else if (CreatingManifest(action)) {
      summary->SetText(("Saved manifest for " + std::to_string(sources.size()) + " files.").c_str());
    } else {
      hideMatches->SetEnabled(true);
      RenderVerification();
    }
    if (closing) PostMessage(B_QUIT_REQUESTED);
  }
public:
  ManifestWindow(uint32 command, std::vector<std::string> files,
                 std::map<std::string, NodeIdentity> selected,
                 std::shared_ptr<const JobReportStore> copyReport = {}, int64_t sourceSize = -1)
      : BWindow(BRect(100, 100, 850, (VerifyingManifest(command) || command == kReceipt) ? 510 : 315),
                TitleFor(command), B_TITLED_WINDOW, B_AUTO_UPDATE_SIZE_LIMITS),
        action(command), hasDestination(!VerifyingManifest(command)),
        listedSize(sourceSize), sources(std::move(files)), identities(std::move(selected)), report(std::move(copyReport)) {
    const auto &first = report ? report->copyDestination : sources.front();
    const std::string folder = first.substr(0, first.rfind('/') + 1);
    std::string initial = DisplayName(first);
    const char *label = "Manifest:", *button = "Check again";
    if (action == kReceipt) {
      initial = Join(report->copyDestination, "copy-receipt.sha256");
      button = "Save receipt";
    } else if (CreatingManifest(action)) {
      initial = folder + (action == kCreateSfvManifest ? "checksums.sfv" : "checksums.sha256");
      button = "Save manifest";
    } else if (action == kSplitFile) {
      initial = first + ".parts";
      label = "New set folder:";
      button = "Split";
    } else if (action == kCombineParts) {
      initial = folder + "combined";
      label = "New output file:";
      button = "Combine";
    }
    path = new BTextControl("manifest path", label, initial.c_str(), nullptr);
    summary = new BStringView("manifest status", "");
    run = new BButton("manifest run", button, new BMessage(kRun));
    cancel = new BButton("manifest cancel", B_TRANSLATE("Cancel"), new BMessage(kStop));
    auto layout = BLayoutBuilder::Group<>(this, B_VERTICAL, 8);
    layout.SetInsets(B_USE_WINDOW_INSETS);
    if (hasDestination) {
      path->SetModificationMessage(new BMessage(kEdited));
      browse = new BButton("manifest browse", B_TRANSLATE("Browse…"), new BMessage(kBrowse));
      layout.AddGroup(B_HORIZONTAL, 6).Add(path).Add(browse).End();
      if (action == kReceipt) {
        summary->SetText(B_TRANSLATE("Recheck delivered files and save a new manifest in the copy destination."));
      } else if (action == kSplitFile) {
        partSize = new BTextControl("part size", B_TRANSLATE("Part size (B, KiB, MiB):"), "1048576", nullptr);
        partSize->SetModificationMessage(new BMessage(kPartPlan));
        partPlan = new BStringView("file parts preview", "");
        layout.Add(partSize).Add(partPlan);
        UpdatePartPlan();
        summary->SetText(B_TRANSLATE("Choose a new folder for the numbered parts and their manifest."));
      } else if (action == kCombineParts) {
        summary->SetText(B_TRANSLATE("Choose a new filename for the verified contents."));
      } else {
        summary->SetText((std::to_string(sources.size()) +
            " selected. Choose a new file in their folder or a common parent.").c_str());
      }
    } else {
      path->SetEnabled(false);
      layout.Add(path);
    }
    if (VerifyingManifest(action) || action == kReceipt) {
      table = new AdaptiveColumnList("manifest rows", B_WILL_DRAW | B_NAVIGABLE, B_FANCY_BORDER);
      table->SetSortingEnabled(false);
      constexpr float fileWidth = 300, resultWidth = 100;
      table->AddColumn(new BStringColumn("File", fileWidth, 100, 2000, B_TRUNCATE_MIDDLE), 0);
      table->AddColumn(new BStringColumn("Result", resultWidth, 70, 300, B_TRUNCATE_END), 1);
      table->AddColumn(new BStringColumn("Details", 290, 100, 2000, B_TRUNCATE_END), 2);
      if (VerifyingManifest(action)) {
        hideMatches = new BCheckBox(B_TRANSLATE("Hide matching entries"), new BMessage(kFilterResults));
        hideMatches->SetEnabled(false);
        copyExceptions = new BButton("copy manifest exceptions", B_TRANSLATE("Copy exception report"), new BMessage(kCopyExceptions));
        copyExceptions->SetEnabled(false);
        layout.AddGroup(B_HORIZONTAL).Add(hideMatches).Add(copyExceptions).AddGlue().End();
        // Keep File and Result visible together, with room for the list margin
        // and vertical scrollbar. Details may be reached by scrolling.
        table->SetExplicitMinSize(BSize(fileWidth + resultWidth + 40, B_SIZE_UNSET));
      }
      layout.Add(table);
      if (VerifyingManifest(action)) PostMessage(kRun);
    }
    layout.Add(summary).AddGroup(B_HORIZONTAL, 6).AddGlue().Add(cancel).Add(run).End();
    Controls(true);
    AddShortcut('W', B_COMMAND_KEY, new BMessage(B_QUIT_REQUESTED));
    CenterOnScreen();
  }
  ~ManifestWindow() override {
    if (worker.joinable()) {
      stopped = true;
      worker.join();
      --active;
    }
  }
  bool QuitRequested() override {
    if (!worker.joinable()) return true;
    closing = true;
    stopped = true;
    summary->SetText(B_TRANSLATE("Cancelling before closing…"));
    return false;
  }
  void MessageReceived(BMessage *msg) override {
    switch (msg->what) {
    case kFilterResults:
      if (!worker.joinable() && hideMatches && hideMatches->IsEnabled()) RenderVerification();
      return;
    case kCopyExceptions:
      if (!worker.joinable() && copyExceptions && copyExceptions->IsEnabled()) {
        try {
          std::string report = "Manifest: " + DisplayName(sources.front()) + "\nResult\tFile\tDetails\n";
          for (const auto &row : rows) {
            if (row.status == ChecksumStatus::Match) continue;
            report += std::string(ResultName(row.status)) + "\t" + DisplayName(row.name) +
                      "\t" + DisplayName(row.detail) + "\n";
            if (report.size() > kClipboardTextLimit)
              throw std::runtime_error("Exception report exceeds the clipboard limit.");
          }
          PutClipboardText(report);
        } catch (const std::exception &failure) {
          (new BAlert("Copy exception report", failure.what(), B_TRANSLATE("Close")))->Go(nullptr);
        }
      }
      return;
    case kPartPlan:
      if (partPlan) UpdatePartPlan();
      return;
    case kEdited:
      if (hasDestination && !worker.joinable())
        summary->SetText(B_TRANSLATE("Choose a new name; existing files and folders are not replaced."));
      return;
    case kStop:
      if (worker.joinable()) {
        stopped = true;
        summary->SetText(B_TRANSLATE("Cancelling…"));
      }
      return;
    case kDone: Finish(); return;
    case kRun: Start(hasDestination ? std::string(path->Text()) : sources.front()); return;
    case kBrowse: {
      if (!hasDestination || worker.joinable()) return;
      BMessenger target(this);
      picker = std::make_unique<BFilePanel>(B_SAVE_PANEL, &target, nullptr, 0, false,
                                             nullptr, nullptr, true);
      BPath current(path->Text()), parent;
      if (current.GetParent(&parent) == B_OK) {
        picker->SetPanelDirectory(parent.Path());
        picker->SetSaveText(current.Leaf());
      }
      picker->Show();
      return;
    }
    case B_SAVE_REQUESTED: {
      if (!hasDestination || worker.joinable()) return;
      entry_ref directory;
      const char *leaf;
      if (msg->FindRef("directory", &directory) != B_OK ||
          msg->FindString("name", &leaf) != B_OK) return;
      BPath chosen(&directory);
      node_ref expected;
      if (BDirectory(&directory).GetNodeRef(&expected) != B_OK ||
          chosen.Append(leaf) != B_OK) {
        summary->SetText(B_TRANSLATE("The chosen folder is no longer available."));
        return;
      }
      path->SetText(chosen.Path());
      Start(chosen.Path(), {expected.device, expected.node});
      return;
    }
    default: BWindow::MessageReceived(msg);
    }
  }
};
}
void ShowCopyReceipt(std::shared_ptr<const JobReportStore> report) {
  (new ManifestWindow(kReceipt, {}, {}, std::move(report)))->Show();
}
bool ChecksumManifestBusy() { return active.load() != 0; }
void ShowChecksumManifest(const Pane &pane, uint32 action) {
  auto files = pane.Selected();
  if (files.empty() || (!CreatingManifest(action) && files.size() != 1)) {
    if (CreatingManifest(action)) throw std::runtime_error("Select local regular files to hash.");
    if (action == kSplitFile) throw std::runtime_error("Select one local regular file to split.");
    if (action == kCombineParts) throw std::runtime_error("Select the set's parts manifest.");
    throw std::runtime_error("Select one local checksum manifest.");
  }
  auto expected = pane.SelectedLocalIdentities();
  for (const auto &file : files)
    if (file.empty() || file.front() != '/' || IsVirtual(file) || !expected.count(file))
      throw std::runtime_error("Select local files with known identities. Refresh and try again.");
  const auto *row = action == kSplitFile ? pane.ExportModel().OnlySelected() : nullptr;
  const int64_t size = row && row->path == files.front() && row->sizeKnown ? row->size : -1;
  (new ManifestWindow(action, std::move(files), std::move(expected), {}, size))->Show();
}
}
