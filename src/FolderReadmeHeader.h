// SPDX-License-Identifier: MIT
#pragma once
#include "ViewVisibility.h"
#include "WrappedLabel.h"
#include <Button.h>
#include <LayoutBuilder.h>
#include <string>

namespace Listi {
class FolderReadmeHeader : public BGroupView {
public:
  FolderReadmeHeader() : BGroupView("folder readme header", B_VERTICAL, 2) {
    toggle = new BButton("toggle folder readme", "", new BMessage(kToggle));
    toggle->SetFlat(true);
    excerpt = new WrappedLabel("folder readme excerpt", "");
    BLayoutBuilder::Group<>(this, B_VERTICAL, 2)
        .AddGroup(B_HORIZONTAL, 0).Add(toggle).AddGlue().End()
        .Add(excerpt);
    Hide();
  }

  void AllAttached() override {
    BGroupView::AllAttached();
    toggle->SetTarget(this);
  }

  void SetNote(const char *filename = "", const char *text = "") {
    name = filename;
    excerpt->SetMessage(text);
    SetViewVisible(this, !name.empty() && *text);
    UpdateToggle();
  }

  void MessageReceived(BMessage *message) override {
    if (message->what == kToggle) {
      expanded = !expanded;
      UpdateToggle();
      return;
    }
    BGroupView::MessageReceived(message);
  }

private:
  static constexpr uint32 kToggle = 'rdmt';
  BButton *toggle;
  WrappedLabel *excerpt;
  std::string name;
  bool expanded = true;

  void UpdateToggle() {
    toggle->SetLabel(((expanded ? "Hide " : "Show ") + name).c_str());
    SetViewVisible(excerpt, expanded);
  }
};
}
