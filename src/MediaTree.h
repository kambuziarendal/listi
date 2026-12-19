// SPDX-License-Identifier: MIT
#pragma once
#include "MediaTreeState.h"
#include <View.h>
#include <string>

class BButton;
class BSplitView;
class FolderTree;
struct MediaTreeProbe;

// Media page only. Takes ownership of content; navigation uses FolderTree's
// kNavigate message. Call ShowPath after activating a previously hidden page.
class MediaTree final : public BView {
public:
  MediaTree(BHandler *navigationTarget, BView *content);
  void AllAttached() override;
  void MessageReceived(BMessage *) override;
  void SetNavigationEpoch(int64);
  void SetActive(bool);
  void ShowPath(const std::string &);
  void Save(BMessage &) const;
  void Restore(const BMessage &);

private:
  friend struct MediaTreeProbe;
  void DoLayout() override;
  void Apply();
  void SyncPath();
  Listi::MediaTreeState state;
  bool active = true;
  BButton *toggle;
  FolderTree *tree;
  BSplitView *split;
  BView *body;
  std::string path;
};
