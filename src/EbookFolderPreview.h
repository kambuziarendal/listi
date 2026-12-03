// SPDX-License-Identifier: MIT
#pragma once
#include "DisplayPathBytes.h"
#include "FileOperation.h"
#include "ImagePreview.h"
#include "MediaFolderKind.h"
#include "UnavailableVolume.h"
#include "WrappedLabel.h"
#include <LayoutBuilder.h>
#include <ListView.h>
#include <StringItem.h>
#include <Window.h>
#include <memory>

namespace Listi {
class EbookTitleList : public BListView {
  class BookItem : public BStringItem {
  public:
    explicit BookItem(const std::string &name)
        : BStringItem(DisplayPathBytes(name).c_str()), leaf(name) {}
    const std::string leaf;
  };

public:
  EbookTitleList() : BListView("media book titles") {}
  ~EbookTitleList() override { SetSelectionMessage(nullptr); Clear(); }

  bool Present(const MediaFolderInspection *snapshot) {
    Clear();
    if (!snapshot) return true;
    for (const auto &member : snapshot->members) {
      auto item = std::make_unique<BookItem>(member.first);
      if (!AddItem(item.get())) {
        Clear();
        return false;
      }
      item.release();
    }
    if (snapshot->members.size() == 1) Select(0);
    return true;
  }

  const char *SelectedLeaf() const {
    auto *item = static_cast<BookItem *>(ItemAt(CurrentSelection()));
    return item ? item->leaf.c_str() : nullptr;
  }

private:
  void Clear() {
    while (CountItems()) delete RemoveItem(CountItems() - 1);
  }
};

// The reader has verified the whole inspection; check the chosen book once
// more on handoff, then pin the Inspector's own reader to that exact node.
inline bool OpenBookInspector(const MediaFolderInspection &folder, const std::string &leaf) {
  const auto member = folder.members.find(leaf);
  if (member == folder.members.end() || InterruptedVolumes().ContainsDevice(folder.folder.st_dev) ||
      InterruptedVolumes().Contains(folder.path)) return false;
  const std::string file = Join(folder.path, leaf);
  struct stat current{}, parent{};
  if (lstat(folder.path.c_str(), &parent) != 0 || !SameLocalRevision(folder.folder, parent) ||
      lstat(file.c_str(), &current) != 0 || !SameLocalRevision(member->second, current))
    return false;
  auto *window = new BWindow(BRect(120, 100, 900, 650), "Listi: Book Inspector",
      B_TITLED_WINDOW, B_AUTO_UPDATE_SIZE_LIMITS | B_CLOSE_ON_ESCAPE);
  auto *inspector = new ImagePreview(true);
  // The normal Inspector rechecks this node on every read and hides edit actions.
  inspector->ShowSelectedFile(file, node_ref(current.st_dev, current.st_ino));
  BLayoutBuilder::Group<>(window, B_VERTICAL, 3)
      .Add(new WrappedLabel("book path", DisplayPathBytes(file).c_str()), 0)
      .Add(inspector);
  window->AddShortcut('W', B_COMMAND_KEY, new BMessage(B_QUIT_REQUESTED));
  window->MoveOnScreen();
  window->Show();
  return true;
}

}
