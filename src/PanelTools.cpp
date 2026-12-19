// SPDX-License-Identifier: MIT
#include "PanelTools.h"
#include "FolderTabs.h"
#include "ShelfCollectionTab.h"
#include "ShelfCollections.h"
#include "FolderHistory.h"
#include "FlatView.h"
#include "ViewVisibility.h"

#include "ImagePreview.h"
#include "Pane.h"
#include "SearchWindow.h"
#include "PathListPanel.h"
#include <Button.h>
#include <LayoutBuilder.h>
#include <Window.h>
#include <Catalog.h>

#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "PanelTools"


namespace Listi {
void BindPanelClose(BButton& button, BView& page) {
  auto* message = button.Message();
  if (message->HasMessenger("closingView"))
    message->ReplaceMessenger("closingView", BMessenger(&page));
  else
    message->AddMessenger("closingView", BMessenger(&page));
  button.SetTarget(page.Window());
}

PanelTools::PanelTools(int32 index, Pane &list)
    : BGroupView(B_VERTICAL, 0), pane(index), files(list) {
  SetName(pane == 0 ? "first panel tools" : "second panel tools");
  pages[0] = &files;
  tabs = new BGroupView(B_HORIZONTAL, 2);
  tabs->SetName("panel tabs");
  const char *labels[] = {"Files", "Search", "Preview"};
  for (int32 i = 0; i < int32(buttons.size()); ++i) {
    auto *choose = new BMessage(kPanelPage);
    choose->AddInt32("pane", pane);
    choose->AddInt32("page", i);
    buttons[i] = new BButton(labels[i], choose);
    buttons[i]->SetBehavior(BButton::B_TOGGLE_BEHAVIOR);
    tabs->AddChild(buttons[i]);
  }
  auto *showCollection = new BMessage(kPanelPage);
  showCollection->AddInt32("pane", pane);
  showCollection->AddInt32("page", int32(PanelPage::Collection));
  collectionButton = new BButton("Collection", showCollection);
  collectionButton->SetBehavior(BButton::B_TOGGLE_BEHAVIOR);
  tabs->AddChild(collectionButton);
  auto *close = new BMessage(kClosePanelPage);
  close->AddInt32("pane", pane);
  closeButton = new BButton("close panel tool", "×", close);
  closeButton->SetToolTip(B_TRANSLATE("Close this tool and return to files"));
  BLayoutBuilder::Group<>(tabs).AddGlue().Add(closeButton);
  GroupLayout()->AddView(tabs, 0.0f);
  folderBar = new FolderTabs(index, files);
  GroupLayout()->AddView(folderBar, 0.0f);
  AddChild(&files);
  tabs->Hide();
  UpdateTabs();
}

bool PanelTools::Select(PanelPage page) {
  if (!Page(page) || (current != page && !CanLeaveCurrent())) {
    // A toggle button can change itself before its message reaches us.
    UpdateTabs();
    return false;
  }
  ShowPage(page);
  return true;
}

bool PanelTools::AcceptsClose(const BMessage &message) const {
  if (current == PanelPage::Files ||
      message.GetInt32("closingPage", int32(current)) != int32(current))
    return false;
  if (message.HasInt64("tabEpoch") &&
      message.GetInt64("tabEpoch", -1) != closeButton->Message()->GetInt64("tabEpoch", 0))
    return false;
  BMessenger origin;
  return !message.HasMessenger("closingView") ||
         (message.FindMessenger("closingView", &origin) == B_OK &&
          origin == BMessenger(Page(current)));
}

bool PanelTools::CloseCurrent() {
  const auto page = current;
  if (page == PanelPage::Files)
    return true;
  if (!Select(PanelPage::Files))
    return false;
  // A flat snapshot is discarded whenever we leave it. Search and preview
  // pages normally survive tab changes, but not an explicit close.
  if (page != PanelPage::Media && Page(page)) {
    RemovePage(page);
    UpdateTabs();
  }
  return true;
}

bool PanelTools::CanLeaveCurrent() {
  return current != PanelPage::Preview || CloseEditor();
}

bool PanelTools::CloseEditor() {
  auto *preview = static_cast<ImagePreview *>(Page(PanelPage::Preview));
  return !preview || preview->CloseEditor();
}

void PanelTools::EnableTools(bool enabled) {
  toolsEnabled = enabled;
  if (!enabled && !IsTransientPanelPage(current) && current != PanelPage::Collection)
    ShowPage(PanelPage::Files);
  else
    UpdateTabs();
}

void PanelTools::FocusCurrent() {
  switch (current) {
  case PanelPage::Files:
    files.FocusList();
    break;
  case PanelPage::Search:
  case PanelPage::Flat:
  case PanelPage::RecentlyModified: {
    BMessage focus(current == PanelPage::Search ? kSearch : kFlatView);
    Page(current)->MessageReceived(&focus);
    break;
  }
  case PanelPage::Collection:
    Page(current)->FindView("collection references")->MakeFocus();
    break;
  case PanelPage::Imported:
    Page(current)->FindView("search results")->MakeFocus();
    break;
  case PanelPage::Album:
    Page(current)->FindView("album tracks")->MakeFocus();
    break;
  case PanelPage::Media:
  case PanelPage::History:
  case PanelPage::Preview:
    Page(current)->MakeFocus();
    break;
  }
}

bool PanelTools::CanShowMedia() const {
  return current == PanelPage::Files && !files.IsSource() && !IsHidden();
}

void PanelTools::ShowMedia(BView *controls) {
  // Keep both pages attached: their messengers and the file scan stay live.
  if (Page(PanelPage::Media))
    ShowPage(PanelPage::Media);
  else
    Open(PanelPage::Media, controls);
}

void PanelTools::OpenFlat(const std::shared_ptr<Shelf> &shelf) {
  if (current == PanelPage::Files)
    Open(PanelPage::Flat,
         CreateFlatView(BMessenger(Window()), shelf, files.Path(), pane));
}

bool PanelTools::OpenRecentlyModified() {
  if (current == PanelPage::RecentlyModified) {
    BMessage refresh(kRefresh);
    Page(current)->MessageReceived(&refresh);
    return true;
  }
  if (!CanLeaveCurrent()) return false;
  auto *view = CreateRecentlyModifiedView(BMessenger(Window()), pane);
  if (!view) return false;
  Open(PanelPage::RecentlyModified, view);
  return true;
}

void PanelTools::OpenPathList(SearchHit list, std::string folder, PathListFormat format, std::optional<std::string> text, bool fromStdin) {
  if (current == PanelPage::Files)
    Open(PanelPage::Imported,
         CreatePathListPanel(BMessenger(Window()), pane, std::move(list), std::move(folder), format, std::move(text), fromStdin));
}

bool PanelTools::OpenCollection(const ShelfCollection &saved, const std::string &store) {
  if (!CanLeaveCurrent()) return false;
  auto *view = CreateShelfCollectionTab(saved, store);
  if (current == PanelPage::Collection)
    ShowPage(PanelPage::Files);
  if (Page(PanelPage::Collection))
    RemovePage(PanelPage::Collection);
  collectionButton->SetToolTip(saved.name.c_str());
  Open(PanelPage::Collection, view);
  return true;
}

bool PanelTools::OpenHistory(const char *source) {
  if (current != PanelPage::Files) return false;
  Open(PanelPage::History, CreateHistoryPreview(source, pane));
  return true;
}

bool PanelTools::OpenSearch(const BMessage &store) {
  if (Page(PanelPage::Search))
    return Select(PanelPage::Search);
  if (!CanLeaveCurrent())
    return false;
  Open(PanelPage::Search,
       CreatePanelSearch(BMessenger(Window()), pane, files.SearchRoot(), store));
  return true;
}

BMessenger PanelTools::SearchMessenger() const {
  auto *search = Page(PanelPage::Search);
  return search ? BMessenger(search) : BMessenger();
}

ImagePreview &PanelTools::OpenPreview() {
  if (auto *preview = static_cast<ImagePreview *>(Page(PanelPage::Preview))) {
    ShowPage(PanelPage::Preview);
    return *preview;
  }
  auto *preview = new ImagePreview();
  Open(PanelPage::Preview, preview);
  return *preview;
}

void PanelTools::UpdatePreview(const PanelTools &opposite) {
  if (auto *preview = static_cast<ImagePreview *>(Page(PanelPage::Preview)))
    preview->ShowFile(current == PanelPage::Preview ? opposite.SelectedFile()
                                                    : "");
}

std::string PanelTools::SelectedFile() const {
  if (current == PanelPage::Flat)
    return FlatSelectedFile(*Page(current));
  return current == PanelPage::Files ? files.SelectedPath() : "";
}

void PanelTools::Open(PanelPage page, BView *view) {
  const auto index = size_t(page);
  pages[index] = view;
  AddChild(view);
  view->Hide();
  ShowPage(page);
}

void PanelTools::RemovePage(PanelPage page) {
  auto *view = Page(page);
  GroupLayout()->RemoveView(view);
  delete view;
  pages[size_t(page)] = nullptr;
}

void PanelTools::ShowPage(PanelPage page) {
  if (current != page) {
    if (IsTransientPanelPage(current))
      RemovePage(current);
    else
      Page(current)->Hide();
    Page(page)->Show();
    current = page;
    // Retained tabs keep their messenger even after leaving and returning.
    auto *close = closeButton->Message();
    close->SetInt64("tabEpoch", close->GetInt64("tabEpoch", 0) + 1);
  }
  UpdateTabs();
}

void PanelTools::ShowFolderTabs(bool always) {
  alwaysFolderTabs = always;
  folderBar->SetShown(current == PanelPage::Files, always);
}

void PanelTools::UpdateTabs() {
  ShowFolderTabs(alwaysFolderTabs);
  const bool otherTools = Page(PanelPage::Search) || Page(PanelPage::Preview);
  const bool hasCollection = Page(PanelPage::Collection) != nullptr;
  SetViewVisible(tabs, (toolsEnabled && otherTools) || hasCollection);
  SetViewVisible(collectionButton, hasCollection);
  collectionButton->SetValue(current == PanelPage::Collection ? B_CONTROL_ON : B_CONTROL_OFF);
  for (size_t i = 0; i < buttons.size(); ++i) {
    const auto page = PanelPage(i);
    SetViewVisible(buttons[i], pages[i] && (toolsEnabled || page == PanelPage::Files));
    const auto selectedTab = current == PanelPage::Flat ? PanelPage::Files : current;
    buttons[i]->SetValue(page == selectedTab ? B_CONTROL_ON : B_CONTROL_OFF);
  }
  const bool tabTool = current == PanelPage::Search || current == PanelPage::Preview ||
                       current == PanelPage::Collection;
  SetViewVisible(closeButton, tabTool);
  closeButton->Message()->SetInt32("closingPage", int32(current));
  if (tabTool && Window()) BindPanelClose(*closeButton, *Page(current));
  closeButton->SetEnabled(tabTool);
}
} // namespace Listi
