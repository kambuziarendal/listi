// SPDX-License-Identifier: MIT
#include "ChecksumManifestWindow.h"
#include "AdaptiveColumnList.h"
#include "ChecksumManifest.h"
#include "ColumnRows.h"
#include "Pane.h"
#include "VirtualFile.h"
#include <Button.h>
#include <ColumnTypes.h>
#include <Directory.h>
#include <FilePanel.h>
#include <LayoutBuilder.h>
#include <Path.h>
#include <StringView.h>
#include <TextControl.h>
#include <Window.h>
#include <atomic>
#include <memory>
#include <thread>

namespace Listi {
namespace {
constexpr uint32 kRun = 'msgo', kDone = 'msdn', kStop = 'msst', kBrowse = 'msbr', kEdited = 'msed';
std::atomic<int> active{0};

const char *ResultName(ChecksumStatus status) {
  switch (status) {
  case ChecksumStatus::Match: return "Match";
  case ChecksumStatus::Changed: return "Changed";
  case ChecksumStatus::Missing: return "Missing";
  case ChecksumStatus::Unreadable: return "Unreadable";
  }
  return "Unknown";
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

class ManifestWindow : public BWindow {
  const bool create;
  const std::vector<std::string> sources;
  const std::map<std::string, NodeIdentity> identities;
  BTextControl *path;
  BButton *run, *cancel, *browse = nullptr;
  BStringView *summary;
  BColumnListView *table = nullptr;
  std::unique_ptr<BFilePanel> picker;
  std::thread worker;
  std::atomic<bool> stopped{false};
  std::vector<ChecksumRow> rows;
  std::string error;
  bool closing = false;

  void Controls(bool enabled) {
    run->SetEnabled(enabled);
    cancel->SetEnabled(!enabled);
    if (browse) {
      browse->SetEnabled(enabled);
      path->SetEnabled(enabled);
    }
  }
  void Start(const std::string &manifest, NodeIdentity expectedFolder = {}) {
    if (worker.joinable()) return;
    if (manifest.empty() || manifest.front() != '/') {
      summary->SetText("Enter the full local path for the manifest.");
      return;
    }
    if (table) ClearColumnRows(*table);
    rows.clear();
    error.clear();
    stopped = false;
    try {
      worker = std::thread([this, manifest, expectedFolder, target = BMessenger(this)] {
        try {
          TransferControl control;
          control.proceed = [this] { return !stopped.load(); };
          if (create)
            CreateChecksumManifest(manifest, sources, identities, control, expectedFolder);
          else
            rows = VerifyChecksumManifest(manifest, control, identities.at(manifest));
        } catch (const Cancelled &) {
          error = "Cancelled.";
        } catch (const std::exception &failure) {
          error = failure.what();
        }
        target.SendMessage(kDone);
      });
      ++active;
      Controls(false);
      summary->SetText(create ? "Hashing selected files…" : "Checking manifest entries…");
    } catch (const std::exception &failure) {
      summary->SetText(failure.what());
    }
  }
  void Finish() {
    if (!worker.joinable()) return;
    worker.join();
    --active;
    Controls(true);
    if (!error.empty()) {
      const std::string prefix = create ? "Creation did not complete: " : "Verification incomplete: ";
      summary->SetText((prefix + error).c_str());
    } else if (create) {
      summary->SetText(("Saved manifest for " + std::to_string(sources.size()) + " files.").c_str());
    } else {
      size_t matches = 0;
      for (const auto &result : rows) {
        matches += result.status == ChecksumStatus::Match;
        auto *row = new BRow;
        row->SetField(new BStringField(DisplayName(result.name).c_str()), 0);
        row->SetField(new BStringField(ResultName(result.status)), 1);
        row->SetField(new BStringField(DisplayName(result.detail).c_str()), 2);
        table->AddRow(row);
      }
      const std::string text = !rows.empty() && matches == rows.size()
          ? "Verified: all " + std::to_string(matches) + " entries match."
          : "Not verified: " + std::to_string(matches) + " of " +
            std::to_string(rows.size()) + " entries match.";
      summary->SetText(text.c_str());
    }
    if (closing) PostMessage(B_QUIT_REQUESTED);
  }
public:
  ManifestWindow(bool creating, std::vector<std::string> files,
                 std::map<std::string, NodeIdentity> selected)
      : BWindow(BRect(100, 100, 850, creating ? 285 : 510),
                creating ? "Create SHA-256 manifest" : "Verify SHA-256 manifest",
                B_TITLED_WINDOW, B_AUTO_UPDATE_SIZE_LIMITS),
        create(creating), sources(std::move(files)), identities(std::move(selected)) {
    const auto &first = sources.front();
    const std::string initial = create
        ? first.substr(0, first.rfind('/') + 1) + "checksums.sha256" : DisplayName(first);
    path = new BTextControl("manifest path", "Manifest:", initial.c_str(), nullptr);
    summary = new BStringView("manifest status", "");
    run = new BButton("manifest run", create ? "Save manifest" : "Check again", new BMessage(kRun));
    cancel = new BButton("manifest cancel", "Cancel", new BMessage(kStop));
    auto layout = BLayoutBuilder::Group<>(this, B_VERTICAL, 8);
    layout.SetInsets(B_USE_WINDOW_INSETS);
    if (create) {
      path->SetModificationMessage(new BMessage(kEdited));
      browse = new BButton("manifest browse", "Browse…", new BMessage(kBrowse));
      layout.AddGroup(B_HORIZONTAL, 6).Add(path).Add(browse).End();
      summary->SetText((std::to_string(sources.size()) +
          " selected. Choose a new file in their folder or a common parent.").c_str());
    } else {
      path->SetEnabled(false);
      layout.Add(path);
      table = new AdaptiveColumnList("manifest rows", B_WILL_DRAW | B_NAVIGABLE, B_FANCY_BORDER);
      table->SetSortingEnabled(false);
      table->AddColumn(new BStringColumn("File", 300, 100, 2000, B_TRUNCATE_MIDDLE), 0);
      table->AddColumn(new BStringColumn("Result", 100, 70, 300, B_TRUNCATE_END), 1);
      table->AddColumn(new BStringColumn("Details", 290, 100, 2000, B_TRUNCATE_END), 2);
      layout.Add(table);
      PostMessage(kRun);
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
    summary->SetText("Cancelling before closing…");
    return false;
  }
  void MessageReceived(BMessage *msg) override {
    switch (msg->what) {
    case kEdited:
      if (create && !worker.joinable())
        summary->SetText("Choose a new filename; existing files are not replaced.");
      return;
    case kStop:
      if (worker.joinable()) {
        stopped = true;
        summary->SetText("Cancelling…");
      }
      return;
    case kDone: Finish(); return;
    case kRun: Start(create ? std::string(path->Text()) : sources.front()); return;
    case kBrowse: {
      if (!create || worker.joinable()) return;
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
      if (!create || worker.joinable()) return;
      entry_ref directory;
      const char *leaf;
      if (msg->FindRef("directory", &directory) != B_OK ||
          msg->FindString("name", &leaf) != B_OK) return;
      BPath chosen(&directory);
      node_ref expected;
      if (BDirectory(&directory).GetNodeRef(&expected) != B_OK ||
          chosen.Append(leaf) != B_OK) {
        summary->SetText("The chosen folder is no longer available.");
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
bool ChecksumManifestBusy() { return active.load() != 0; }
void ShowChecksumManifest(const Pane &pane, bool create) {
  auto files = pane.Selected();
  if (files.empty() || (!create && files.size() != 1))
    throw std::runtime_error(create ? "Select local regular files to hash." :
                                      "Select one local checksum manifest.");
  auto expected = pane.SelectedLocalIdentities();
  for (const auto &file : files)
    if (file.empty() || file.front() != '/' || IsVirtual(file) || !expected.count(file))
      throw std::runtime_error("Select local files with known identities. Refresh and try again.");
  (new ManifestWindow(create, std::move(files), std::move(expected)))->Show();
}
}
