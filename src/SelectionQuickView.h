// SPDX-License-Identifier: MIT
#pragma once
#include <GroupView.h>
#include <Messenger.h>
#include <Node.h>
#include <string>
#include <vector>

class BButton;
class BStringView;
class ImagePreview;
class Pane;

namespace Listi {
constexpr uint32 kBrowseSelection = 'qvbs';
class SelectionQuickView : public BGroupView {
public:
  static bool CanOpen(const Pane &);
  static SelectionQuickView *Create(Pane &);
  void AttachedToWindow() override;
  void DetachedFromWindow() override;
  void MessageReceived(BMessage *) override;
  bool StepKey(const BMessage &, BView *focus);
  void RestoreOrigin();
private:
  struct File { std::string path; node_ref node; };
  SelectionQuickView(Pane &, std::vector<File>);
  void Step(bool forward);
  void ShowCurrent();
  Pane &origin;
  const std::string folder;
  const node_ref folderNode;
  const BMessenger focus;
  const BPoint scroll;
  const int32 mode;
  const std::vector<File> files;
  size_t index = 0;
  ImagePreview *preview;
  BStringView *position;
  BButton *previous, *next, *done;
};
}
