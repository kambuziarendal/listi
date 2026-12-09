// SPDX-License-Identifier: MIT
#include "MusicAttributeWindow.h"
#include "Common.h"
#include "DisplayPathBytes.h"
#include "MusicAttributeWrite.h"
#include <Button.h>
#include <CheckBox.h>
#include <LayoutBuilder.h>
#include <StringView.h>
#include <Window.h>
#include <algorithm>
#include <filesystem>
#include <memory>
#include <thread>
#include <vector>
#include <Catalog.h>

#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "MusicAttributeWindow"


namespace Listi {
namespace {
constexpr uint32 kChoose = 'mwcf', kWrite = 'mwwr', kComplete = 'mwdn';

BStringView* Value(const std::string& name, const std::string& text) {
  auto* view = new BStringView(name.c_str(), text.c_str());
  view->SetExplicitMinSize(BSize(64, B_SIZE_UNSET));
  view->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));
  view->SetTruncation(B_TRUNCATE_END);
  view->SetToolTip(text.c_str());
  return view;
}

class MusicAttributeWindow final : public BWindow {
public:
  MusicAttributeWindow(BWindow& parent, BMessenger pane, const std::string& path,
                       std::shared_ptr<MusicAttributeWrite> preview)
      : BWindow(BRect(0, 0, 690, 260), B_TRANSLATE("Listi: Write music attributes"), B_TITLED_WINDOW_LOOK,
                B_MODAL_SUBSET_WINDOW_FEEL, B_AUTO_UPDATE_SIZE_LIMITS),
        preview(std::move(preview)), pane(pane),
        folder(std::filesystem::path(path).parent_path().string()) {
    auto layout = BLayoutBuilder::Group<>(this, B_VERTICAL, B_USE_DEFAULT_SPACING);
    auto grid = layout.SetInsets(B_USE_WINDOW_SPACING)
        .Add(Value("write target", DisplayPathBytes(path)))
        .AddGrid(B_USE_DEFAULT_SPACING, B_USE_SMALL_SPACING);
    grid.Add(new BStringView(nullptr, B_TRANSLATE("Tracker attribute")), 0, 0)
        .Add(new BStringView(nullptr, B_TRANSLATE("Current file value")), 1, 0)
        .Add(new BStringView(nullptr, B_TRANSLATE("Accepted in Listi")), 2, 0)
        .SetColumnWeight(0, 0).SetColumnWeight(1, 1).SetColumnWeight(2, 1);
    int32 row = 1;
    for (const auto& field : this->preview->Fields()) {
      std::string label = field.name + (field.type == B_INT32_TYPE ? " (integer)" : " (text)");
      auto* check = new BCheckBox(field.name.c_str(), label.c_str(), new BMessage(kChoose));
      check->SetEnabled(field.selectable);
      checks.push_back(check);
      grid.Add(check, 0, row)
          .Add(Value(field.name + " current", field.before), 1, row)
          .Add(Value(field.name + " accepted", field.after), 2, row);
      ++row;
    }
    const bool hasChanges = std::any_of(checks.begin(), checks.end(),
        [](BCheckBox* check) { return check->IsEnabled(); });
    const char* message = this->preview->ReadOnly() ? "This file or its volume is read-only. No fields can be written."
        : hasChanges ? "Select the fields to write. Embedded audio tags will not change."
                     : "No accepted fields are available to change.";
    status = Value("write status", message);
    close = new BButton("cancel write", B_TRANSLATE("Cancel"), new BMessage(B_QUIT_REQUESTED));
    write = new BButton("write fields", B_TRANSLATE("Write selected fields"), new BMessage(kWrite));
    write->SetEnabled(false);
    grid.End().AddGlue().Add(status)
        .AddGroup(B_HORIZONTAL).AddGlue().Add(close).Add(write).End();
    GetLayout()->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNLIMITED));
    AddToSubset(&parent);
    CenterIn(parent.Frame());
    MoveOnScreen();
  }

  bool QuitRequested() override { return !writing; }

  void MessageReceived(BMessage* message) override {
    switch (message->what) {
      case kChoose:
        write->SetEnabled(!writing && !Selected().empty());
        return;
      case kWrite:
        if (write->IsEnabled()) Write();
        return;
      case kComplete:
        Finish(message->GetString("outcome", "Write result unavailable. Check the file in Properties."));
        return;
      default:
        BWindow::MessageReceived(message);
    }
  }

private:
  std::vector<size_t> Selected() const {
    std::vector<size_t> selected;
    for (size_t i = 0; i < checks.size(); ++i)
      if (checks[i]->IsEnabled() && checks[i]->Value() == B_CONTROL_ON)
        selected.push_back(i);
    return selected;
  }

  void Status(const std::string& text) {
    status->SetText(text.c_str());
    status->SetToolTip(text.c_str());
  }

  void Write() {
    auto selected = Selected();
    if (selected.empty() || writing) return;
    writing = true;
    for (auto* check : checks) check->SetEnabled(false);
    write->SetEnabled(false);
    close->SetEnabled(false);
    Status("Writing selected attributes…");
    try {
      std::thread([model = preview, selected = std::move(selected), done = BMessenger(this)] {
        std::string outcome;
        try {
          size_t count = model->Apply(selected);
          outcome = "Wrote " + std::to_string(count) + (count == 1 ? " attribute." : " attributes.");
        } catch (const std::exception& error) {
          outcome = "Write stopped: " + std::string(error.what());
        }
        BMessage reply(kComplete);
        reply.AddString("outcome", outcome.c_str());
        done.SendMessage(&reply);
      }).detach();
    } catch (const std::exception&) {
      Finish("Could not start writing. No fields were written.");
    }
  }

  void Finish(const std::string& text) {
    writing = false;
    Status(text);
    close->SetLabel(B_TRANSLATE("Close"));
    close->SetEnabled(true);
    // Some fields may have been written before an error. Refresh, but never
    // allow retrying against a preview whose original values may now be stale.
    BMessage refresh(kMusicRecognitionApplied);
    refresh.AddString("folder", folder.c_str());
    pane.SendMessage(&refresh);
  }

  std::shared_ptr<MusicAttributeWrite> preview;
  BMessenger pane;
  std::string folder;
  std::vector<BCheckBox*> checks;
  BButton *close, *write;
  BStringView* status;
  bool writing = false;
};
}

void OpenMusicAttributeWindow(BWindow& parent, BMessenger pane, const std::string& path) {
  auto preview = std::make_shared<MusicAttributeWrite>(path);
  (new MusicAttributeWindow(parent, pane, path, std::move(preview)))->Show();
}
}
