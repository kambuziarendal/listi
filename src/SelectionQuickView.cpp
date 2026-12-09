// SPDX-License-Identifier: MIT
#include "SelectionQuickView.h"
#include "Common.h"
#include "DisplayPathBytes.h"
#include "ImagePreview.h"
#include "Pane.h"
#include "UnavailableVolume.h"
#include <Button.h>
#include <LayoutBuilder.h>
#include <NodeMonitor.h>
#include <StringView.h>
#include <Window.h>
#include <fs_info.h>
#include <sys/stat.h>
#include <utility>
#include <Catalog.h>

#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "SelectionQuickView"


namespace Listi {
namespace {
constexpr uint32 kBackOne = 'qvbo', kForwardOne = 'qvfo';
}
bool SelectionQuickView::CanOpen(const Pane &pane) {
  const auto device = pane.FolderIdentity().first;
  fs_info volume{};
  return pane.SelectionRevision() >= 0 && !pane.IsSearchList() && pane.Path()[0] == '/' &&
      pane.LastSelectionSummary().files && device >= 0 &&
      !InterruptedVolumes().ContainsDevice(device) &&
      fs_stat_dev(device, &volume) == B_OK && !(volume.flags & B_FS_IS_SHARED);
}

SelectionQuickView *SelectionQuickView::Create(Pane &pane) {
  if (!CanOpen(pane)) return nullptr;
  std::vector<File> files;
  for (const auto *row : pane.DisplayedRows()) {
    if (!row->parent && !row->directory && !row->unmountedDisk && row->kind == 0 &&
        row->sizeKnown && row->device == pane.FolderIdentity().first && row->node >= 0 &&
        pane.ExportModel().IsSelected(row->path))
      files.push_back({row->path, node_ref(dev_t(row->device), ino_t(row->node))});
  }
  return files.empty() ? nullptr : new SelectionQuickView(pane, std::move(files));
}

SelectionQuickView::SelectionQuickView(Pane &pane, std::vector<File> selection)
    : BGroupView("selection quick view", B_VERTICAL, 4), origin(pane), folder(pane.Path()),
      folderNode(pane.FolderIdentity().first, pane.FolderIdentity().second),
      focus(pane.Window()->CurrentFocus()), scroll(pane.ScrollPosition()), mode(pane.CurrentView()),
      files(std::move(selection)) {
  position = new BStringView("selection position", "");
  position->SetExplicitMinSize(BSize(100, B_SIZE_UNSET));
  previous = new BButton("previous selected", B_TRANSLATE("Previous file"), new BMessage(kBackOne));
  next = new BButton("next selected", B_TRANSLATE("Next file"), new BMessage(kForwardOne));
  done = new BButton("close selection", B_TRANSLATE("Close"), new BMessage(kCloseQuickView));
  done->SetToolTip(B_TRANSLATE("Close Quick view (Esc)"));
  preview = new ImagePreview();
  BLayoutBuilder::Group<>(this).SetInsets(4)
      .Add(position).Add(preview)
      .AddGroup(B_HORIZONTAL, 4).Add(previous).Add(next).AddGlue().Add(done).End();
}

void SelectionQuickView::AttachedToWindow() {
  BGroupView::AttachedToWindow();
  previous->SetTarget(this);
  next->SetTarget(this);
  done->SetTarget(Window());
  watch_node(&folderNode, B_WATCH_DIRECTORY | B_WATCH_NAME, BMessenger(this));
  ShowCurrent();
}

void SelectionQuickView::DetachedFromWindow() {
  stop_watching(BMessenger(this));
  BGroupView::DetachedFromWindow();
}

void SelectionQuickView::ShowCurrent() {
  const auto &file = files[index];
  struct stat st{};
  const bool available = !InterruptedVolumes().ContainsDevice(file.node.device) &&
      lstat(file.path.c_str(), &st) == 0 && S_ISREG(st.st_mode) &&
      st.st_dev == file.node.device && st.st_ino == file.node.node;
  const auto label = std::to_string(index + 1) + " of " + std::to_string(files.size()) +
      ": " + DisplayPathBytes(Leaf(file.path)) + (available ? "" : " (unavailable)");
  position->SetText(label.c_str());
  position->SetToolTip(label.c_str());
  preview->ShowSelectedFile(available ? file.path : "", file.node);
  previous->SetEnabled(index > 0);
  next->SetEnabled(index + 1 < files.size());
}

void SelectionQuickView::Step(bool forward) {
  if (forward && index + 1 < files.size()) ++index;
  else if (!forward && index > 0) --index;
  else return;
  ShowCurrent();
}

bool SelectionQuickView::StepKey(const BMessage &key, BView *view) {
  const auto ch = key.GetInt32("raw_char", key.GetString("bytes", "")[0]);
  if ((ch != B_LEFT_ARROW && ch != B_RIGHT_ARROW) ||
      key.GetInt32("modifiers", 0) & (B_COMMAND_KEY | B_CONTROL_KEY | B_SHIFT_KEY | B_OPTION_KEY))
    return false;
  if (!origin.FileListContains(view)) {
    while (view && view != this) view = view->Parent();
    if (!view) return false;
  }
  Step(ch == B_RIGHT_ARROW);
  return true;
}

void SelectionQuickView::MessageReceived(BMessage *message) {
  switch (message->what) {
  case kBackOne: case kForwardOne: Step(message->what == kForwardOne); break;
  case B_NODE_MONITOR: ShowCurrent(); break;
  default: BGroupView::MessageReceived(message);
  }
}

void SelectionQuickView::RestoreOrigin() {
  if (folder != origin.Path() || mode != origin.CurrentView() || !origin.IsSource()) return;
  auto *view = dynamic_cast<BView *>(focus.Target(nullptr));
  if (view && view->Window() == origin.Window() && !view->IsHidden()) view->MakeFocus();
  else origin.FocusList();
  origin.RestoreScroll(scroll);
}
}
