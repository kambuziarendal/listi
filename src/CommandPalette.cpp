// SPDX-License-Identifier: MIT
#include "CommandPalette.h"
#include "DisplayPathBytes.h"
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
#include <algorithm>
#include <set>
#include <Catalog.h>

#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "CommandPalette"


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
    std::vector<std::string> words;
    for (auto pos = filtered.find_first_not_of(" \t"); pos != filtered.npos;
         pos = filtered.find_first_not_of(" \t", pos)) {
      const auto end = filtered.find_first_of(" \t", pos);
      words.push_back(filtered.substr(pos, end - pos));
      if (end == filtered.npos) break;
      pos = end;
    }
    // Keep the original first choice for Enter whenever the whole phrase matches.
    std::vector<size_t> scattered;
    for (size_t i = 0; i < choices.size(); ++i) {
      const BString label(choices[i].label.c_str());
      if (filtered.empty() || label.IFindFirst(filtered.c_str()) >= 0)
        matches.push_back(i);
      else if (words.size() >= 2 && std::all_of(words.begin(), words.end(),
          [&](const std::string &word) { return label.IFindFirst(word.c_str()) >= 0; }))
        scattered.push_back(i);
    }
    matches.insert(matches.end(), scattered.begin(), scattered.end());
    const auto count = matches.size();
    matches.erase(std::remove_if(matches.begin(), matches.end(), [&](size_t index) {
      auto *item = new BStringItem(choices[index].label.c_str());
      if (list->AddItem(item)) return false;
      delete item;
      return true;
    }), matches.end());
    if (!matches.empty()) list->Select(0);
    status->SetText(matches.size() != count ? "Could not display all matches." : matches.empty() ? "No matches" : "↑ ↓ to select, Enter to open, Esc to cancel");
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
      : BWindow(BRect(0,0,580,360), B_TRANSLATE("Command palette"), B_TITLED_WINDOW_LOOK,
                B_MODAL_SUBSET_WINDOW_FEEL, B_AUTO_UPDATE_SIZE_LIMITS),
        owner(&parent), choices(std::move(items)) {
    query = new BTextControl("palette query", B_TRANSLATE("Search:"), "", nullptr);
    query->SetToolTip(B_TRANSLATE("Search words in any order. Exact phrases appear first."));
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
    choices.push_back({"Folder: " + DisplayPathBytes(label), request});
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
