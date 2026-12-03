// SPDX-License-Identifier: MIT
#pragma once
#include "MediaFolderKindWindow.h"
#include "MediaFolderKind.h"
#include "ViewVisibility.h"
#include <Button.h>
#include <GroupView.h>
#include <LayoutBuilder.h>
#include <StringView.h>

namespace Listi {
class MediaFolderHintStrip : public BGroupView {
public:
  MediaFolderHintStrip() : BGroupView("media folder hint", B_HORIZONTAL, 4) {
    // A local, non-modal suggestion, not a warning or a label on disk.
    const rgb_color yellow{255, 243, 184, 255};
    SetViewColor(yellow);
    label = new BStringView("media hint text", "");
    label->SetViewColor(yellow);
    label->SetLowColor(yellow);
    label->SetHighColor(35, 30, 16);
    label->SetTruncation(B_TRUNCATE_END);
    label->SetExplicitMinSize(BSize(40, B_SIZE_UNSET));
    edit = new BButton("media hint edit", "Edit folder tags…", nullptr);
    dismiss = new BButton("media hint dismiss", "Dismiss", nullptr);
    BLayoutBuilder::Group<>(this, B_HORIZONTAL, 4).SetInsets(5, 1)
        .Add(label, 1).Add(edit).Add(dismiss);
    Hide();
  }

  void Update(MediaFolderKind kind, int32 pane, int64 scan) {
    if (kind == MediaFolderKind::None) {
      SetViewVisible(this, false);
      return;
    }
    if (scan != displayedScan || kind != displayedKind) {
      displayedScan = scan;
      displayedKind = kind;
      const std::string text = std::string("Suggested: ") + MediaFolderKindName(kind);
      label->SetText(text.c_str());
      label->SetToolTip("Suggested from filenames; not saved. Edit to inspect this folder.");
      for (auto *button : {edit, dismiss}) {
        auto *message = new BMessage(button == edit ? kInspectMediaFolder : kDismissMediaFolderHint);
        message->AddInt32("hintPane", pane);
        message->AddInt64("hintScan", scan);
        button->SetMessage(message);
      }
    }
    SetViewVisible(this, true);
  }

private:
  BStringView *label;
  BButton *edit, *dismiss;
  int64 displayedScan = -1;
  MediaFolderKind displayedKind = MediaFolderKind::None;
};
}
