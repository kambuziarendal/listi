// SPDX-License-Identifier: MIT
#include "ShelfCollectionTab.h"
#include "AdaptiveColumnList.h"
#include "FileSearch.h"
#include "NameFilter.h"
#include "ShelfCollections.h"
#include "ShelfRows.h"
#include <Button.h>
#include <GroupView.h>
#include <LayoutBuilder.h>
#include <StringView.h>
#include <memory>
#include <stdexcept>
#include <thread>
#include <Catalog.h>

#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "ShelfCollectionTab"


namespace Listi {
namespace {
constexpr uint32 kTabResolved = 'sctr', kRememberSelection = 'scsl', kSizesChecked = 'scsz';

class CollectionPage : public BGroupView {
public:
  CollectionPage(const ShelfCollection &saved, const std::string &store)
      : BGroupView("saved collection", B_VERTICAL, 4), saved(saved), store(store),
        title("Collection: " + saved.name),
        header(new BStringView("collection title", title.c_str())),
        remember(new BButton("remember selection", B_TRANSLATE("Remember selection"), new BMessage(kRememberSelection))),
        rows(new AdaptiveColumnList("collection references", B_WILL_DRAW | B_NAVIGABLE,
                                    B_FANCY_BORDER)) {
    header->SetExplicitMinSize(BSize(0, B_SIZE_UNSET));
    header->SetTruncation(B_TRUNCATE_MIDDLE);
    header->SetText((title + " (checking references...)").c_str());
    AddShelfColumns(*rows);
    rows->SetSortingEnabled(false);
    rows->SetSelectionMode(B_MULTIPLE_SELECTION_LIST);
    remember->SetEnabled(false);
    BLayoutBuilder::Group<>(this).Add(header).Add(rows).Add(remember);
  }

  void AttachedToWindow() override {
    BGroupView::AttachedToWindow();
    remember->SetTarget(this);
    if (started) return;
    started = true;
    const BMessenger target(this);
    try {
      // This tab owns a snapshot. Resolution must never load or clear the working Shelf.
      std::thread([target, model = resolved, entries = saved.entries]() mutable {
        BMessage done(kTabResolved);
        try {
          model->Load(std::move(entries), 0);
        } catch (const std::exception &e) {
          done.AddString("error", e.what());
        }
        target.SendMessage(&done);
      }).detach();
    } catch (const std::exception &e) {
      header->SetText(e.what());
    }
  }

  void MessageReceived(BMessage *message) override {
    if (message->what == kRememberSelection) {
      if (remember->IsEnabled())
        RememberSelection();
      return;
    }
    if (message->what == kSizesChecked) {
      checkingSizes = false;
      remember->SetEnabled(true);
      if (const char *error = message->GetString("error", nullptr)) {
        header->SetText(error);
        return;
      }
      if (SelectedPaths() != selectionBeforeRule) {
        header->SetText(B_TRANSLATE("Selection changed. Apply the size rule again."));
        return;
      }
      rows->DeselectAll();
      int32 index, count = 0;
      while (message->FindInt32("match", count, &index) == B_OK) {
        rows->AddToSelection(rows->RowAt(index));
        ++count;
      }
      header->SetText((title + " (selected by size rule: " + std::to_string(count) + ")").c_str());
      return;
    }
    if (message->what != kTabResolved) {
      BGroupView::MessageReceived(message);
      return;
    }
    if (const char *error = message->GetString("error", nullptr)) {
      header->SetText(error);
      return;
    }
    header->SetText(title.c_str());
    const auto snapshot = resolved->Snapshot();
    const auto selected = MatchShelfSelection(saved.entries, saved.selectedPaths, snapshot.entries);
    for (const auto &entry : snapshot.entries) {
      auto *row = new ShelfRow(entry);
      rows->AddRow(row);
      if (selected.count(entry.path) && entry.proof && entry.State() == ShelfState::Ready)
        rows->AddToSelection(row);
    }
    remember->SetEnabled(true);
  }

  void SelectMatchingNames(const std::string &expression) {
    if (!remember->IsEnabled()) {
      header->SetText(B_TRANSLATE("Wait for collection references to finish loading."));
      return;
    }
    const auto needle = FoldName(expression);
    rows->DeselectAll();
    int32 matches = 0;
    for (int32 i = 0; i < rows->CountRows(); ++i) {
      auto *row = static_cast<ShelfRow *>(rows->RowAt(i));
      const auto name = static_cast<BStringField *>(row->GetField(0))->String();
      if (FoldName(name).find(needle) != std::string::npos) {
        rows->AddToSelection(row);
        ++matches;
      }
    }
    header->SetText((title + " (selected by name rule: " + std::to_string(matches) + ")").c_str());
  }

  void SelectMatchingSizes(const SearchRequest &request) {
    if (!remember->IsEnabled()) {
      header->SetText(B_TRANSLATE("Wait for collection references to finish checking."));
      return;
    }
    try {
      const auto filters = CompileSearchFilters(request.filters);
      const auto needle = FoldName(request.expression);
      selectionBeforeRule = SelectedPaths();
      const BMessenger target(this);
      std::thread([target, filters, needle, snapshot = resolved->Snapshot()] {
        BMessage done(kSizesChecked);
        try {
          for (size_t i = 0; i < snapshot.entries.size(); ++i) {
            const auto &entry = snapshot.entries[i];
            const auto leaf = entry.path.substr(entry.path.find_last_of('/') + 1);
            struct stat info;
            if (FoldName(leaf).find(needle) == std::string::npos || !entry.VerifiedRegularFile(info) ||
                !filters.Matches(entry.path, info)) continue;
            if (done.AddInt32("match", int32(i)) != B_OK)
              throw std::runtime_error("Could not collect all matching references.");
          }
        } catch (const std::exception &e) {
          done.MakeEmpty();
          done.AddString("error", e.what());
        }
        target.SendMessage(&done);
      }).detach();
      checkingSizes = true;
      remember->SetEnabled(false);
      header->SetText(B_TRANSLATE("Checking current file sizes…"));
    } catch (const std::exception &e) {
      header->SetText(e.what());
    }
  }

  std::vector<SelectionDocument> SelectedDocuments() const {
    if (checkingSizes) throw std::runtime_error("Wait for the size rule to finish.");
    return resolved->Snapshot().SelectedDocuments(SelectedPaths());
  }

private:
  std::set<std::string> SelectedPaths() const {
    std::set<std::string> selected;
    for (auto *row = rows->CurrentSelection(); row; row = rows->CurrentSelection(row))
      selected.insert(static_cast<ShelfRow *>(row)->path);
    return selected;
  }

  void RememberSelection() {
    try {
      const auto snapshot = resolved->Snapshot();
      const auto selected = SelectedPaths();
      for (const auto &entry : snapshot.entries)
        if (selected.count(entry.path) && (!entry.proof || entry.State() != ShelfState::Ready))
          throw std::runtime_error("Only verified, ready references can be remembered.");
      auto paths = MatchShelfSelection(snapshot.entries, selected, saved.entries);
      if (paths.size() != selected.size())
        throw std::runtime_error("The selection does not identify distinct original files.");
      ShelfCollections::SaveSelection(store, saved, paths);
      saved.selectedPaths = std::move(paths);
      header->SetText((title + " (remembered selection: " +
                       std::to_string(selected.size()) + ")").c_str());
    } catch (const std::exception &error) {
      header->SetText(error.what());
    }
  }

  ShelfCollection saved;
  std::string store;
  bool started = false, checkingSizes = false;
  std::set<std::string> selectionBeforeRule;
  std::shared_ptr<Shelf> resolved = std::make_shared<Shelf>();
  std::string title;
  BStringView *header;
  BButton *remember;
  AdaptiveColumnList *rows;
};
}
void ApplyCollectionNameRule(BView &page, const std::string &expression) {
  static_cast<CollectionPage &>(page).SelectMatchingNames(expression);
}

void ApplyCollectionSizeRule(BView &page, const SearchRequest &request) {
  static_cast<CollectionPage &>(page).SelectMatchingSizes(request);
}

std::vector<SelectionDocument> SelectedCollectionDocuments(BView &page) {
  return static_cast<CollectionPage &>(page).SelectedDocuments();
}

BView *CreateShelfCollectionTab(const ShelfCollection &saved, const std::string &store) {
  return new CollectionPage(saved, store);
}
}
