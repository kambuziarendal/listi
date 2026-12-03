// SPDX-License-Identifier: MIT
#include "CommandPalette.h"
#include "SavedPlaces.h"
#include "WorkingSets.h"
#include <LayoutBuilder.h>
#include <ListView.h>
#include <MenuItem.h>
#include <ScrollView.h>
#include <String.h>
#include <StringView.h>
#include <TextControl.h>
#include <TextView.h>
#include <Window.h>
#include <set>

namespace Listi {
namespace {
constexpr uint32 kFilterPalette = 'cpfl', kChooseResult = 'cpch';
struct Choice {
  std::string label;
  BMessage request;
};

// Keep only messages and labels from the snapshot, not pointers to dynamic menu items.
template<class Visitor>
bool VisitActions(BMenu &menu, const std::string &prefix, const Visitor &visit) {
  for (int32 i = 0; i < menu.CountItems(); ++i) {
    auto item = menu.ItemAt(i);
    if (!item->IsEnabled() || !item->Label()) continue;
    const auto label = prefix + item->Label();
    if (auto submenu = item->Submenu()) {
      if (VisitActions(*submenu, label + " / ", visit)) return true;
    } else if (item->Message() && item->Message()->what != kCommandPalette && visit(*item, label)) {
      return true;
    }
  }
  return false;
}

class Palette : public BWindow {
  BMessenger owner;
  std::vector<Choice> choices;
  std::vector<size_t> matches;
  BTextControl *query;
  BListView *list;
  BStringView *status;
  std::string filtered;
  bool closing = false;

  void Filter() {
    filtered = query->Text();
    while (list->CountItems()) delete list->RemoveItem(int32(0));
    matches.clear();
    for (size_t i = 0; i < choices.size(); ++i) {
      if (!filtered.empty() && BString(choices[i].label.c_str()).IFindFirst(filtered.c_str()) < 0) continue;
      matches.push_back(i);
      list->AddItem(new BStringItem(choices[i].label.c_str()));
    }
    if (!matches.empty()) list->Select(0);
    status->SetText(matches.empty() ? "No matches" : "↑ ↓ to select, Enter to open, Esc to cancel");
  }
  void Choose() {
    if (filtered != query->Text()) Filter();
    auto row = list->CurrentSelection();
    if (closing || row < 0 || size_t(row) >= matches.size()) return;
    closing = true;
    owner.SendMessage(&choices[matches[row]].request);
    PostMessage(B_QUIT_REQUESTED);
  }
public:
  Palette(BWindow &parent, std::vector<Choice> items, const std::string &notice)
      : BWindow(BRect(0,0,580,360), "Command palette", B_TITLED_WINDOW_LOOK,
                B_MODAL_SUBSET_WINDOW_FEEL, B_AUTO_UPDATE_SIZE_LIMITS),
        owner(&parent), choices(std::move(items)) {
    query = new BTextControl("palette query", "Search:", "", nullptr);
    query->SetModificationMessage(new BMessage(kFilterPalette));
    list = new BListView("palette results");
    list->SetInvocationMessage(new BMessage(kChooseResult));
    status = new BStringView("palette status", "");
    auto layout = BLayoutBuilder::Group<>(this, B_VERTICAL);
    layout.SetInsets(B_USE_WINDOW_SPACING).Add(query)
        .Add(new BScrollView("palette scroll", list, 0, false, true)).Add(status);
    if (!notice.empty()) layout.Add(new BStringView("palette load notice", notice.c_str()));
    Filter();
    query->MakeFocus();
    AddToSubset(&parent);
    CenterIn(parent.Frame());
    MoveOnScreen();
  }
  void DispatchMessage(BMessage *m, BHandler *target) override {
    if (m->what == B_KEY_DOWN) {
      const auto key = m->GetString("bytes", "");
      if (key[0] && !key[1]) {
        switch (key[0]) {
        case B_ESCAPE: PostMessage(B_QUIT_REQUESTED); return;
        case B_ENTER: Choose(); return;
        case B_UP_ARROW: case B_DOWN_ARROW: {
          if (filtered != query->Text()) Filter();
          const int32 next = list->CurrentSelection() + (key[0] == B_UP_ARROW ? -1 : 1);
          if (next >= 0 && next < list->CountItems()) {
            list->Select(next);
            list->ScrollToSelection();
          }
          return;
        }
        }
      }
    }
    BWindow::DispatchMessage(m, target);
  }
  void MessageReceived(BMessage *m) override {
    if (m->what == kFilterPalette) {
      if (filtered != query->Text()) Filter();
    } else if (m->what == kChooseResult) Choose();
    else BWindow::MessageReceived(m);
  }
};
}

void OpenCommandPalette(BWindow &window, BMenu &menu, const SavedPlaces &places,
                        const std::vector<std::string> &recent, int side) {
  std::vector<Choice> choices;
  VisitActions(menu, "", [&](BMenuItem &item, const std::string &label) {
    BMessage request(kPaletteAction);
    request.AddString("label", label.c_str());
    request.AddMessage("action", item.Message());
    choices.push_back({"Action: " + label, request});
    return false;
  });
  std::set<std::string> seen;
  auto folder = [&](const std::string &path, const std::string &label) {
    if (!seen.insert(path).second) return;
    BMessage request(kPaletteFolder);
    request.AddString("path", path.c_str());
    request.AddInt32("side", side);
    choices.push_back({"Folder: " + label, request});
  };
  for (const auto &place : places.Items()) folder(place.path, place.name + " / " + place.path);
  for (const auto &path : recent) folder(path, path);
  std::string notice;
  try {
    for (const auto &name : WorkingSetNames()) {
      BMessage request(kOpenWorkingSet);
      request.AddString("setName", name.c_str());
      choices.push_back({"Working set: " + name, request});
    }
  } catch (const std::exception &error) {
    notice = std::string("Working sets unavailable: ") + error.what();
  }
  (new Palette(window, std::move(choices), notice))->Show();
}

bool InvokePaletteAction(BMenu &menu, const BMessage &request) {
  BMessage action;
  if (request.FindMessage("action", &action) != B_OK) return false;
  return VisitActions(menu, "", [&](BMenuItem &item, const std::string &label) {
    return label == request.GetString("label", "") && item.Message()->what == action.what &&
           item.Message()->HasSameData(action) && static_cast<BInvoker &>(item).Invoke() == B_OK;
  });
}
}
