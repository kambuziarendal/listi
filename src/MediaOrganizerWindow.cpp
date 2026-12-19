// SPDX-License-Identifier: MIT
#include "PluginLoader.h"
#include "MediaOrganizer.h"
#include "DisplayPathBytes.h"
#include <Button.h>
#include <LayoutBuilder.h>
#include <MenuField.h>
#include <MenuItem.h>
#include <PopUpMenu.h>
#include <ScrollView.h>
#include <TextView.h>
#include <Window.h>
#include <algorithm>
#include <thread>
#include <Catalog.h>

#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "MediaOrganizerWindow"


namespace Listi {
namespace {
constexpr uint32 preview = 'mogp', apply = 'moga', finished = 'mogf', option = 'mogo';
class Organizer : public BWindow {
public:
  Organizer(std::string path, dev_t dev, ino_t ino, OrganizeScope initial)
    : BWindow(BRect(100,100,780,520),B_TRANSLATE("Organize media"),B_TITLED_WINDOW,B_AUTO_UPDATE_SIZE_LIMITS),
      path(std::move(path)), device(dev), inode(ino), scope(initial) {
    auto* modes = new BPopUpMenu("Method");
    for (auto label : {"Group by BFS attribute","Collect into folders"}) {
      auto* msg = new BMessage(option);
      msg->AddBool("attributes", modes->CountItems()==0);
      modes->AddItem(new BMenuItem(label,msg));
    }
    modes->ItemAt(0)->SetMarked(true);
    auto* kinds = new BPopUpMenu("Show");
    for (auto label : {"All media","Movies","Series"}) {
      auto* msg = new BMessage(preview);
      msg->AddInt32("scope", kinds->CountItems());
      kinds->AddItem(new BMenuItem(label,msg));
    }
    kinds->ItemAt(int(initial))->SetMarked(true);
    method = new BMenuField("method",B_TRANSLATE("Method:"),modes);
    filter = new BMenuField("scope",B_TRANSLATE("Show:"),kinds);
    details = new BTextView("organizer preview");
    details->MakeEditable(false);
    details->SetWordWrap(false);
    auto* scroll = new BScrollView("rows",details,0,true,true);
    scroll->SetExplicitMinSize(BSize(400,190));
    commit = new BButton("apply",B_TRANSLATE("Apply"),new BMessage(apply));
    refresh = new BButton("preview",B_TRANSLATE("Preview again"),new BMessage(preview));
    BLayoutBuilder::Group<>(this,B_VERTICAL).SetInsets(8)
      .AddGroup(B_HORIZONTAL).Add(method).Add(filter).End()
      .Add(scroll).AddGroup(B_HORIZONTAL).Add(refresh).AddGlue().Add(commit).End();
    modes->SetTargetForItems(this);
    kinds->SetTargetForItems(this);
    CenterOnScreen();
    PostMessage(preview);
  }
  bool QuitRequested() override { return !busy; }
  void MessageReceived(BMessage* m) override {
    if (m->what == finished) {
      // The worker is finished writing plan/report before the join.
      worker.join();
      busy = false;
      method->SetEnabled(true); filter->SetEnabled(true); refresh->SetEnabled(true);
      Present();
      return;
    }
    if (m->what != preview && m->what != option && m->what != apply) {
      BWindow::MessageReceived(m); return;
    }
    if (busy) return;
    if (m->what == option) {
      attributes = m->GetBool("attributes",true);
      Present();
      return;
    }
    const bool write = m->what == apply;
    if (write && !commit->IsEnabled()) return;
    if (!write) scope = OrganizeScope(m->GetInt32("scope",int(scope)));
    busy = true;
    method->SetEnabled(false); filter->SetEnabled(false); refresh->SetEnabled(false); commit->SetEnabled(false);
    details->SetText(write ? B_TRANSLATE("Applying preview…") : B_TRANSLATE("Inspecting local files…"));
    worker = std::thread([this,write] {
      lines.clear(); valid = false;
      try {
        if (write) {
          ApplyOrganizer(plan,attributes,lines);
          lines.emplace_back("Complete. Preview again before making further changes.");
        } else {
          plan = PreviewOrganizer(path,device,inode,scope);
          conflict = OrganizerConflict(plan);
          valid = true;
        }
      } catch (const std::exception& e) { lines.push_back(e.what()); }
      PostMessage(finished);
    });
  }
  ~Organizer() override { if (worker.joinable()) worker.join(); }
private:
  void Present() {
    std::string text;
    if (valid && attributes) {
      std::map<std::string,std::vector<std::string>> groups;
      for (const auto& r : plan.rows)
        groups[r.hasGroup ? r.savedGroup : r.group].push_back(r.source+(r.hasGroup ? " (existing)" : ""));
      text = "Listi:MediaGroup — files stay in place. Existing attributes are kept.\n";
      for (const auto& [group,files] : groups) {
        text += "\n"+DisplayPathBytes(group)+"\n";
        for (const auto& name : files) text += "    "+DisplayPathBytes(name)+"\n";
      }
      if (!plan.bfs) text += "BFS attributes are unavailable here.\n";
    } else if (valid) {
      text = "Publish a new copy without replacing; keep each confirmed original in Trash.\n\n";
      for (const auto& r : plan.rows)
        text += DisplayPathBytes(r.source)+" → "+DisplayPathBytes(r.group+"/"+r.leaf)+"\n";
      if (!conflict.empty()) text += DisplayPathBytes(conflict)+"\n";
    }
    if (valid && scope == OrganizeScope::All)
      for (const auto& name : plan.unchanged) text += "Unchanged: "+DisplayPathBytes(name)+"\n";
    for (const auto& line : lines) text += DisplayPathBytes(line)+"\n";
    if (valid && plan.rows.empty()) text += "No unambiguous media groups.\n";
    details->SetText(text.c_str());
    commit->SetEnabled(valid && (attributes ? plan.bfs && std::any_of(plan.rows.begin(),plan.rows.end(),
                        [](const auto& r){return !r.hasGroup;}) : !plan.rows.empty() && conflict.empty()));
  }
  std::string path;
  dev_t device;
  ino_t inode;
  OrganizeScope scope;
  bool busy = false, attributes = true, valid = false;
  BMenuField *method,*filter;
  BTextView* details;
  BButton *commit,*refresh;
  OrganizePlan plan;
  std::vector<std::string> lines;
  std::string conflict;
  std::thread worker;
};
}
BWindow* OpenMediaOrganizer(const std::string& path,dev_t dev,ino_t ino,OrganizeScope scope) {
  if (!MediaPlugin()) return nullptr;
  auto* w = new Organizer(path,dev,ino,scope);
  w->Show();
  return w;
}
}
