// SPDX-License-Identifier: MIT
#include "FolderSyncReview.h"
#include "AdaptiveScrollView.h"
#include "DisplayPathBytes.h"
#include "WrappedLabel.h"
#include <Button.h>
#include <LayoutBuilder.h>
#include <ListView.h>
#include <Messenger.h>
#include <StringItem.h>
#include <StringView.h>
#include <Window.h>
#include <memory>
#include <stdexcept>
#include <Catalog.h>

#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "FolderSyncReview"


namespace Listi {
namespace {
constexpr uint32 kSelected = 'syrs', kToRight = 'syrr', kToLeft = 'syrl',
                 kSkip = 'sysk', kApply = 'syap';

const char *ActionLabel(SyncDirection choice) {
  switch (choice) {
  case SyncDirection::LeftToRight: return "Left → right";
  case SyncDirection::RightToLeft: return "Right → left";
  default: return "Skip";
  }
}

class SyncReview : public BWindow {
  BMessenger owner;
  int64 id;
  BListView *list;
  BButton *toRight, *toLeft, *skip, *apply;
  WrappedLabel *selected;
  BStringView *count;
  struct Item : BStringItem {
    std::string description;
    bool toRight, toLeft;
    SyncDirection choice = SyncDirection::Skip;
    Item(const CompareEntry &entry, const SyncRow &row)
        : BStringItem(""), description(DisplayPathBytes(entry.relative) + ": " + row.reason),
          toRight(row.leftToRight), toLeft(row.rightToLeft) { UpdateText(); }
    void UpdateText() {
      SetText((std::string(ActionLabel(choice)) + "   " + description).c_str());
    }
  };
  size_t approved = 0;
  bool submitted = false;
  Item *Current() const {
    return static_cast<Item *>(list->ItemAt(list->CurrentSelection()));
  }
  void UpdateControls() {
    const auto *row = Current();
    toRight->SetEnabled(row && row->toRight);
    toLeft->SetEnabled(row && row->toLeft);
    skip->SetEnabled(row && row->choice != SyncDirection::Skip);
    selected->SetMessage(row ? row->description.c_str() : "Select a row to review its direction.");
    apply->SetEnabled(approved != 0);
    count->SetText((std::to_string(approved) + " approved of " +
                    std::to_string(list->CountItems())).c_str());
  }
  void Choose(SyncDirection choice) {
    auto *row = Current();
    if (!row || (choice == SyncDirection::LeftToRight && !row->toRight) ||
        (choice == SyncDirection::RightToLeft && !row->toLeft)) return;
    if (row->choice != SyncDirection::Skip) --approved;
    row->choice = choice;
    if (choice != SyncDirection::Skip) ++approved;
    row->UpdateText();
    list->InvalidateItem(list->CurrentSelection());
    UpdateControls();
  }
public:
  SyncReview(BWindow &parent, const CompareResult &result,
             const std::vector<SyncRow> &rows, int64 reviewID)
      : BWindow(BRect(0, 0, 660, 430), B_TRANSLATE("Listi: Review two-way sync"),
                B_TITLED_WINDOW_LOOK, B_MODAL_SUBSET_WINDOW_FEEL,
                B_AUTO_UPDATE_SIZE_LIMITS | B_CLOSE_ON_ESCAPE),
        owner(&parent), id(reviewID) {
    list = new BListView("sync rows", B_SINGLE_SELECTION_LIST);
    list->SetSelectionMessage(new BMessage(kSelected));
    list->SetTarget(this);
    auto scroll = new AdaptiveScrollView("sync rows scroll", list, true);
    scroll->SetExplicitMinSize(BSize(360, 120));
    selected = new WrappedLabel("selected sync row", "");
    toRight = new BButton("approve left to right", B_TRANSLATE("Left → right"), new BMessage(kToRight));
    toLeft = new BButton("approve right to left", B_TRANSLATE("Right → left"), new BMessage(kToLeft));
    skip = new BButton("skip sync row", B_TRANSLATE("Skip"), new BMessage(kSkip));
    apply = new BButton("apply sync", B_TRANSLATE("Apply approved"), new BMessage(kApply));
    count = new BStringView("sync approval count", "");
    const auto roots = "Left: " + DisplayPathBytes(result.leftFolder.canonical) +
                       "\nRight: " + DisplayPathBytes(result.rightFolder.canonical);
    BLayoutBuilder::Group<>(this, B_VERTICAL, 6).SetInsets(10)
        .Add(new WrappedLabel("sync folders", roots.c_str()), 0)
        .Add(new WrappedLabel("sync scope", B_TRANSLATE("Choose a copy direction for each file to approve. "
            "Existing targets are backed up before replacement. Nothing is deleted.")), 0)
        .Add(scroll).Add(selected, 0)
        .AddGroup(B_HORIZONTAL, 6).Add(toRight).Add(toLeft).Add(skip).AddGlue().End()
        .AddGroup(B_HORIZONTAL, 6).Add(count).AddGlue()
        .Add(new BButton("cancel sync", B_TRANSLATE("Cancel"), new BMessage(B_QUIT_REQUESTED))).Add(apply).End();
    for (const auto &row : rows) {
      auto item = std::make_unique<Item>(result.entries.at(row.index), row);
      if (!list->AddItem(item.get())) throw std::runtime_error("Could not display all sync rows.");
      item.release();
    }
    if (list->CountItems()) list->Select(0);
    UpdateControls();
    AddToSubset(&parent);
    CenterIn(parent.Frame());
    MoveOnScreen();
  }
  ~SyncReview() override {
    while (list->CountItems()) delete list->RemoveItem(list->CountItems() - 1);
  }
  bool QuitRequested() override {
    if (!submitted) {
      BMessage cancel(kSyncReviewClosed);
      cancel.AddInt64("review", id);
      owner.SendMessage(&cancel);
    }
    return true;
  }
  void MessageReceived(BMessage *message) override {
    // A second click cannot start another Apply while the close is queued.
    if (submitted && message->what == kApply) return;
    switch (message->what) {
    case kSelected: UpdateControls(); return;
    case kToRight: Choose(SyncDirection::LeftToRight); return;
    case kToLeft: Choose(SyncDirection::RightToLeft); return;
    case kSkip: Choose(SyncDirection::Skip); return;
    case kApply: {
      if (!approved) return;
      std::vector<uint8> choices;
      choices.reserve(list->CountItems());
      for (int32 i = 0; i < list->CountItems(); ++i)
        choices.push_back(static_cast<uint8>(static_cast<Item *>(list->ItemAt(i))->choice));
      BMessage done(kSyncReviewClosed);
      if (done.AddInt64("review", id) != B_OK ||
          done.AddData("choices", B_RAW_TYPE, choices.data(), choices.size()) != B_OK ||
          owner.SendMessage(&done) != B_OK) {
        selected->SetMessage("Could not send the approved rows. Cancel and compare again.");
        return;
      }
      submitted = true;
      PostMessage(B_QUIT_REQUESTED);
      return;
    }
    default: BWindow::MessageReceived(message);
    }
  }
};
}
void ShowFolderSyncReview(BWindow &owner, const CompareResult &result,
                          const std::vector<SyncRow> &rows, int64 reviewID) {
  (new SyncReview(owner, result, rows, reviewID))->Show();
}
}
