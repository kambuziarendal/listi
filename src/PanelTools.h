// SPDX-License-Identifier: MIT
#pragma once
#include <optional>

#include <GroupView.h>
#include <Messenger.h>
#include <array>
#include <string>
#include <memory>

class BButton;
class ImagePreview;
class Pane;

namespace Listi {
struct SearchHit;
enum class PathListFormat;
class Shelf;
struct ShelfCollection;
class FolderTabs;
enum class PanelPage : int32 { Files, Search, Preview, Flat, History, Imported, Collection, RecentlyModified, Media, Album };
inline bool IsTransientPanelPage(PanelPage page) {
  return page == PanelPage::Flat || page == PanelPage::History ||
         page == PanelPage::Imported || page == PanelPage::RecentlyModified || page == PanelPage::Album;
}
inline constexpr uint32 kPanelPage = 'ptpg', kClosePanelPage = 'ptcl';

// Target a specific mounted page, not whatever happens to be in the pane later.
void BindPanelClose(BButton& button, BView& page);

// Keep the Pane and any open tools attached when switching pages. Detaching
// would invalidate their messengers and interrupt scans and searches.
class PanelTools : public BGroupView {
public:
  PanelTools(int32 pane, Pane &files);

  FolderTabs &FolderBar() const { return *folderBar; }
  void ShowFolderTabs(bool always);
  Pane &Files() const { return files; }
  PanelPage Current() const { return current; }
  BView *Page(PanelPage page) const { return pages[size_t(page)]; }
  bool Select(PanelPage page);
  bool AcceptsClose(const BMessage &message) const;
  bool CloseCurrent();
  bool CloseEditor();
  void EnableTools(bool enabled);
  void FocusCurrent();
  bool CanShowMedia() const;
  void ShowMedia(BView *controls);
  void OpenAlbum(BGroupView *player);
  bool OpenRecentlyModified();
  void OpenFlat(const std::shared_ptr<Shelf> &shelf);
  void OpenPathList(SearchHit list, std::string folder, PathListFormat format, std::optional<std::string> text = {}, bool fromStdin = false);
  bool OpenHistory(const char *source);
  bool OpenCollection(const ShelfCollection &, const std::string &store);
  bool OpenSearch(const BMessage &store);
  BMessenger SearchMessenger() const;
  ImagePreview &OpenPreview();
  void UpdatePreview(const PanelTools &opposite);
  std::string SelectedFile() const;

private:
  bool CanLeaveCurrent();
  void Open(PanelPage page, BView *view);
  void RemovePage(PanelPage page);
  void ShowPage(PanelPage page);
  void UpdateTabs();

  const int32 pane;
  Pane &files;
  PanelPage current = PanelPage::Files;
  bool toolsEnabled = false;
  BGroupView *tabs;
  FolderTabs *folderBar;
  bool alwaysFolderTabs = false;
  BButton *collectionButton, *closeButton;
  std::array<BView *, size_t(PanelPage::Album) + 1> pages{};
  std::array<BButton *, 3> buttons{};
};
} // namespace Listi
