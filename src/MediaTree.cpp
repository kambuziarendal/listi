// SPDX-License-Identifier: MIT
#include "MediaTree.h"
#include "FolderTree.h"
#include <Button.h>
#include <Catalog.h>
#include <LayoutBuilder.h>
#include <Message.h>
#include <SplitView.h>
#include <algorithm>

#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "MediaTree"

namespace {
constexpr uint32 kToggle = 'mTrV';
constexpr const char *kShown = "media:tree:shown";
constexpr const char *kShare = "media:tree:share";

class TreeSplit final : public BSplitView {
public:
  explicit TreeSplit(Listi::MediaTreeState &s) : BSplitView(B_HORIZONTAL, 0), state(s) {}

  void MouseUp(BPoint where) override {
    BSplitView::MouseUp(where);
    if (!IsItemCollapsed(0))
      state.Remember(ItemWeight(0), ItemWeight(1));
  }

private:
  Listi::MediaTreeState &state;
};
}

MediaTree::MediaTree(BHandler *target, BView *content)
    : BView("media tree", B_SUPPORTS_LAYOUT),
      toggle(new BButton("media tree toggle", B_TRANSLATE("Hide tree"), new BMessage(kToggle))),
      tree(new FolderTree(target)), split(new TreeSplit(state)), body(content) {
  split->AddChild(tree, state.share);
  split->AddChild(body, 1 - state.share);
  split->SetCollapsible(false);
  // Do not let the optional column impose a permanent minimum panel width.
  split->SetExplicitMinSize(BSize(body->MinSize().width, B_SIZE_UNSET));
  BLayoutBuilder::Group<>(this, B_VERTICAL, 0)
      .AddGroup(B_HORIZONTAL, 0).Add(toggle).AddGlue().End()
      .Add(split);
}

void MediaTree::AllAttached() {
  BView::AllAttached();
  toggle->SetTarget(this);
  Apply();
  SyncPath();
}

void MediaTree::DoLayout() {
  // FrameResized is queued and can describe an earlier layout. Choose the
  // columns from the current bounds before laying out the split.
  Apply();
  BView::DoLayout();
}

void MediaTree::SetNavigationEpoch(int64 value) {
  tree->SetNavigationEpoch(value);
}

void MediaTree::SetActive(bool value) {
  if (active == value) return;
  active = value;
  if (active) toggle->Show(); else toggle->Hide();
  Apply();
}

void MediaTree::Apply() {
  const float width = Bounds().Width();
  const bool fits = active && state.Fits(width, std::max(160.0f, body->MinSize().width), split->SplitterSize());
  const bool changed = state.Update(fits);
  toggle->SetEnabled(fits);
  toggle->SetLabel(state.shown ? B_TRANSLATE("Hide tree") : B_TRANSLATE("Show tree"));
  if (!changed)
    return;
  split->SetItemCollapsed(0, !state.shown);
  if (state.shown) {
    split->SetItemWeight(0, state.share, false);
    split->SetItemWeight(1, 1 - state.share, true);
    SyncPath();
  } else {
    tree->Reset();
  }
}

void MediaTree::ShowPath(const std::string &folder) {
  path = folder;
  SyncPath();
}

void MediaTree::SyncPath() {
  if (!Window() || !state.shown)
    return;
  if (path.empty() || path.front() != '/' || path.find('\0') != std::string::npos)
    tree->Reset();
  else
    tree->ShowPath(path);
}

void MediaTree::MessageReceived(BMessage *message) {
  if (message->what != kToggle) {
    BView::MessageReceived(message);
    return;
  }
  state.enabled = !state.enabled;
  Apply();
}

void MediaTree::Save(BMessage &settings) const {
  settings.SetBool(kShown, state.enabled);
  settings.SetFloat(kShare, state.share);
}

void MediaTree::Restore(const BMessage &settings) {
  state.Restore(settings.GetBool(kShown, true),
                settings.GetFloat(kShare, Listi::MediaTreeState{}.share));
  split->SetItemWeight(0, state.share, false);
  split->SetItemWeight(1, 1 - state.share, true);
  Apply();
}
