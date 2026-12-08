// SPDX-License-Identifier: MIT
#include "Common.h"
#include <Application.h>
#include <cmath>
#include <cstring>
#include <iostream>
#include <limits>
int main() {
  BApplication app("application/x-vnd.Kambuzi-Listi-PreferencesTest");
  int checks=0, failures=0;
  auto check=[&](bool ok,const char *label) {
    ++checks;failures+=!ok;
    std::cout<<(ok?"PASS ":"FAIL ")<<label<<std::endl;
  };
  Preferences live;
  Preferences other;
  other.Load(BMessage());
  check(!live.commanderKeys && !other.commanderKeys,
        "new and older settings both leave Commander shortcuts off");
  check(!live.copyCompletionSound && !other.copyCompletionSound, "new and legacy preferences are silent");
  check(!live.shortcutHints && !other.shortcutHints, "new and legacy settings leave shortcut hints off");
  check(!live.renameBinding && !other.renameBinding, "default Rename shortcut for new and legacy settings");
  check(other.menuPlacement.empty(), "older preferences inherit the menu catalog defaults");
  Preferences menuEditor = live;
  menuEditor.menuPlacement[kCreateLink] = true;
  auto linkDelta = menuEditor.SharedChanges(&live);
  Preferences concurrent = live;
  concurrent.menuPlacement[kPreferences] = false;
  auto menuDialog = menuEditor.Save();
  menuDialog.AddMessage("sharedChanges", &linkDelta);
  concurrent.ApplyDialog(menuDialog);
  Preferences restoredMenus;
  restoredMenus.Load(concurrent.Save());
  check(restoredMenus.menuPlacement.size() == 2 && restoredMenus.menuPlacement.at(kCreateLink) &&
            !restoredMenus.menuPlacement.at(kPreferences),
        "a stale menu editor changes only its commands and both choices survive restart");
  restoredMenus.ApplyShared(live.SharedChanges(&menuEditor));
  check(!restoredMenus.menuPlacement.count(kCreateLink) && restoredMenus.menuPlacement.count(kPreferences),
        "resetting a menu override leaves the concurrent edit intact");
  concurrent.ApplyShared(restoredMenus.SharedChanges());
  check(concurrent.menuPlacement == restoredMenus.menuPlacement,
        "the full shared snapshot replaces stale overrides on a primary-window save");
  Preferences custom = live;
  custom.renameBinding = 2;
  other.ApplyShared(custom.SharedChanges(&live));
  Preferences reopenedRename;
  reopenedRename.Load(other.Save());
  check(reopenedRename.renameBinding == 2, "custom Rename shortcut survives sharing and reopening");
  BMessage invalidRename;
  invalidRename.AddInt32("renameBinding", -1);
  other.ApplyShared(invalidRename);
  check(!other.renameBinding, "invalid stored Rename binding safely restores Command+R");
  Preferences hints = live;
  hints.shortcutHints = true;
  other.ApplyShared(hints.SharedChanges(&live));
  Preferences reopenedHints;
  reopenedHints.Load(other.Save());
  check(reopenedHints.shortcutHints, "shortcut hints survive reopening");
  other.ApplyShared(live.SharedChanges(&hints));
  reopenedHints.Load(other.Save());
  check(!reopenedHints.shortcutHints, "turning shortcut hints off survives reopening");
  auto disabled = other;
  disabled.embeddedPlayback = false;
  Preferences playbackPrefs;
  playbackPrefs.Load(disabled.Save());
  check(other.embeddedPlayback && !playbackPrefs.embeddedPlayback, "built-in playback opt-out survives reopen");
  playbackPrefs.ApplyShared(other.SharedChanges(&disabled));
  check(playbackPrefs.embeddedPlayback, "built-in playback can be enabled again");
  Preferences audible = other;
  audible.copyCompletionSound = true;
  other.ApplyShared(audible.SharedChanges(&other));
  Preferences reopenedSound;
  reopenedSound.Load(other.Save());
  check(reopenedSound.copyCompletionSound, "copy completion sound survives reopening");
  other.ApplyShared(live.SharedChanges(&audible));
  check(!other.copyCompletionSound, "disabling copy sound propagates");
  auto commander = other;
  commander.commanderKeys = true;
  other.ApplyShared(commander.SharedChanges(&other));
  Preferences withCommander;
  withCommander.Load(other.Save());
  check(withCommander.commanderKeys, "Commander shortcuts survive restart");
  auto unchangedDialog = commander.Save();
  BMessage noChanges = commander.SharedChanges(&commander);
  unchangedDialog.AddMessage("sharedChanges", &noChanges);
  commander.commanderKeys = false;
  other.ApplyShared(commander.SharedChanges(&other));
  other.ApplyDialog(unchangedDialog);
  check(!other.commanderKeys,
        "turning off Commander shortcuts survives an unrelated stale dialog");
  check(other.separateWindows, "older archives default to separate windows");
  check(!other.operationsInWindow, "older settings keep integrated operations");
  Preferences popupSettings = other;
  popupSettings.operationsInWindow = true;
  BMessage popupDelta = popupSettings.SharedChanges(&other);
  Preferences staleDialog = other;
  other.ApplyShared(popupDelta);
  Preferences popupReopened;
  popupReopened.Load(other.Save());
  check(popupReopened.operationsInWindow, "separate operations window survives restart");
  BMessage dialogResult = staleDialog.Save();
  BMessage unchanged = staleDialog.SharedChanges(&staleDialog);
  dialogResult.AddMessage("sharedChanges", &unchanged);
  other.ApplyDialog(dialogResult);
  check(other.operationsInWindow, "unrelated stale settings dialog preserves the live mode");
  other.ApplyShared(staleDialog.SharedChanges(&popupSettings));
  check(!other.operationsInWindow, "shared edits can restore integrated presentation");
  check(!live.popupFeedback && !other.popupFeedback, "new and legacy preferences use in-window feedback");
  auto feedbackSettings = other;
  feedbackSettings.popupFeedback = true;
  const auto feedbackDelta = feedbackSettings.SharedChanges(&other);
  check(!feedbackDelta.HasBool("operationsInWindow"), "feedback edits leave Operations placement alone");
  other.ApplyShared(feedbackDelta);
  other.ApplyDialog(dialogResult);
  Preferences reopenedFeedback;
  reopenedFeedback.Load(other.Save());
  check(reopenedFeedback.popupFeedback && !reopenedFeedback.operationsInWindow,
        "popup feedback survives a stale dialog and restart with integrated Operations");
  other.ApplyShared(staleDialog.SharedChanges(&feedbackSettings));
  check(!other.popupFeedback, "explicit in-window selection propagates");
  Preferences edited = other;
  edited.separateWindows = false;
  BMessage delta = edited.SharedChanges(&other);
  other.workspace = Workspace::einn;
  other.icons = false;
  other.ApplyShared(delta);
  check(!other.separateWindows && !other.icons && other.IsEinn(),
        "shared edit preserves unrelated appearance and window layout");
  Preferences reopened;
  reopened.Load(other.Save());
  check(!reopened.separateWindows, "separate windows preference survives restart");
  auto stale=live.Save();
  stale.ReplaceBool("icons",false);stale.ReplaceFloat("fontSize",17);
  live.SetPaneMode(0,3);live.SetPaneMode(1,2);
  live.paneTree[0]=true;live.paneTree[1]=true;
  live.workspace=Workspace::einn;live.singlePane=1;
  live.preview=true;live.folderViews["/synthetic"].mode=1;
  live.ApplyDialog(stale);
  check(live.IsEinn() && live.singlePane==1,"stale preferences dialog preserves active workspace");
  Preferences restored;restored.Load(live.Save());
  check(restored.IsEinn() && restored.singlePane==1,"workspace and chosen panel survive restart");
  check(restored.buttons && restored.paneTree[1] && restored.preview,"hidden Tviskipt options remain stored");
  Preferences buttons;
  check(buttons.ActionButtonsVisible(), "older preferences inherit visible function buttons");
  buttons.tviskiptButtons = 0;
  Preferences resumed;
  resumed.Load(buttons.Save());
  check(!resumed.ActionButtonsVisible() && resumed.buttons,
        "Tviskipt-only hide survives restart without changing the layout default");
  resumed.workspace = Workspace::smidja;
  check(resumed.ActionButtonsVisible(), "Smidja still uses the layout default");
  resumed.smidjaButtons = 0;
  resumed.tviskiptButtons = 1;
  resumed.Load(resumed.Save());
  resumed.ApplyDialog(stale);
  check(!resumed.ActionButtonsVisible(), "Smidja hide survives restart and stale settings");
  resumed.workspace = Workspace::tviskipt;
  check(resumed.ActionButtonsVisible(), "Tviskipt visibility is independent of Smidja");
  resumed.tviskiptButtons = 0;
  resumed.ApplyDialog(stale);
  check(!resumed.ActionButtonsVisible(), "stale appearance dialog preserves the quick toggle");
  resumed.ApplyLayout(WorkspaceLayout{});
  check(!resumed.ActionButtonsVisible(), "loading a profile does not adopt another quick toggle");
  resumed.buttons = false;
  resumed.tviskiptButtons = 1;
  check(resumed.ActionButtonsVisible(), "quick toggle can show the bank against a hidden default");
  auto invalidBank = resumed.Save();
  invalidBank.ReplaceInt32("tviskiptButtons", 99);
  resumed.Load(invalidBank);
  check(!resumed.ActionButtonsVisible() && resumed.tviskiptButtons == -1,
        "invalid quick toggle falls back to the layout default");
  BMessage legacy;restored.Load(legacy);
  check(!restored.IsEinn() && restored.singlePane==0,"older settings default to Tviskipt");
  legacy.AddBool("simpleWorkspace",true);legacy.AddInt32("singlePane",42);restored.Load(legacy);
  check(restored.IsEinn() && restored.singlePane==0,"invalid stored pane cannot select outside workspace");
  live.workspace=Workspace::askr;
  live.ApplyDialog(stale);
  check(live.workspace==Workspace::askr,"stale dialog preserves Askr");
  restored.Load(live.Save());
  check(restored.workspace==Workspace::askr && restored.singlePane==1,"Askr and active pane survive restart");
  check(live.Save().GetBool("simpleWorkspace",false),"Askr fallback is Einn on older versions");
  BMessage invalid;invalid.AddInt32("workspace",99);restored.Load(invalid);
  check(!restored.SinglePane(),"unknown workspace safely defaults to Tviskipt");
  check(!live.icons && live.font.Size()==17,"dialog appearance fields apply");
  restored.Load(live.Save()); restored.workspace=Workspace::tviskipt;
  check(restored.PaneMode(0)==3 && restored.PaneMode(1)==2,"stale dialog preserves current pane modes");
  check(live.paneTree[0] && live.paneTree[1],"stale dialog preserves both trees");
  check(live.preview && live.folderViews["/synthetic"].mode==1,"stale dialog preserves preview and folder overrides");
  live.workspace=Workspace::smidja;live.smidjaSidebar[0]=SidebarMode::Hidden;
  live.smidjaSidebar[1]=SidebarMode::Favorites;live.smidjaPreview=false;
  live.ApplyDialog(stale);
  check(live.IsSmidja() && !live.SinglePane(),"stale dialog preserves Smidja");
  restored.Load(live.Save());
  check(restored.IsSmidja() && restored.smidjaSidebar[0] == SidebarMode::Hidden &&
        restored.smidjaSidebar[1] == SidebarMode::Favorites &&
        !restored.smidjaPreview,"Smidja customization survives restart");
  check(!live.Save().GetBool("simpleWorkspace",true),"Smidja rolls back safely to Tviskipt");
  BMessage oldSmidja;oldSmidja.AddInt32("workspace",3);restored.Load(oldSmidja);
  check(restored.IsSmidja() && restored.smidjaSidebar[0] == SidebarMode::FolderTree &&
        restored.smidjaSidebar[1] == SidebarMode::FolderTree &&
        restored.smidjaPreview,"Smidja defaults expose both trees and preview");
  // Numeric identities from existing installations must not change.
  for (int32 id = 0; id < 4; ++id) {
    const auto expected = static_cast<Workspace>(id);
    BMessage old; old.AddInt32("workspace", id);
    old.AddBool("workbenchLeftTree", false);
    old.AddBool("workbenchRightTree", true);
    old.AddBool("workbenchPreview", false);
    restored.Load(old);
    check(restored.workspace == expected, "legacy workspace number preserves layout");
    check(restored.smidjaSidebar[0] == SidebarMode::Hidden &&
        restored.smidjaSidebar[1] == SidebarMode::FolderTree && !restored.smidjaPreview,
          "legacy Smidja layout survives upgrade");
    auto saved = restored.Save();
    check(saved.GetInt32("workspace", -1) == id &&
          !strcmp(saved.GetString("workspaceId", ""), WorkspaceId(expected)),
          "new save includes stable numeric alias and canonical ASCII ID");
    check(!saved.GetBool("workbenchLeftTree", true) && saved.GetBool("workbenchRightTree", false) &&
          !saved.GetBool("workbenchPreview", true), "older app can read saved Smidja fields");
    BMessage canonical; canonical.AddString("workspaceId", WorkspaceId(expected));
    canonical.AddBool("smidjaLeftTree", false); canonical.AddBool("smidjaRightTree", true);
    canonical.AddBool("smidjaPreview", false); restored.Load(canonical);
    check(restored.workspace == expected && restored.smidjaSidebar[0] == SidebarMode::Hidden &&
          restored.smidjaSidebar[1] == SidebarMode::FolderTree && !restored.smidjaPreview, "canonical-only settings load");
    // Simulate an older version modifying fields while newer aliases remain.
    saved.ReplaceInt32("workspace", (id + 1) % 4);
    saved.ReplaceBool("workbenchLeftTree", true);
    saved.ReplaceBool("workbenchPreview", true);
    restored.Load(saved);
    check(static_cast<int32>(restored.workspace) == (id + 1) % 4 &&
          restored.smidjaSidebar[0] == SidebarMode::FolderTree && restored.smidjaPreview,
          "rollback edits override stale canonical aliases");
  }
  BMessage unknown; unknown.AddString("workspaceId", "unknown"); restored.Load(unknown);
  check(restored.workspace == Workspace::tviskipt, "unknown ID defaults to Tviskipt");
  check(!strcmp(WorkspaceName(Workspace::smidja), "Smiðja") &&
        !strcmp(WorkspaceName(Workspace::tviskipt), "Tvískipt"), "display names preserve Unicode");
  Preferences views;
  views.workspace=Workspace::einn;
  check(views.PaneMode(0)==0 && views.PaneMode(1)==0,
        "Einn starts both panels in Details");
  views.workspace=Workspace::smidja;
  check(views.PaneMode(0)==0, "other workspaces still start in Details");
  views.SetPaneMode(0, MillerMode);
  views.folderViews["/remembered"].mode=MillerMode;
  views.folderViews["/size"].sorting = PaneSort{1, false};
  views.folderViews["/date"].sorting = PaneSort{2, true};
  views.folderViews["/rank"].sorting = PaneSort{3, false};
  views.folderViews["/rank"].sortAttribute = "Listi:rank";
  const std::vector<std::string> columns{"Listi:label", "Listi:priority"};
  views.folderViews["/size"].columns = columns;
  views.folderViews["/size"].groupByType = true;
  views.folderViews["/date"].columns.emplace();
  auto dialog=views; // Opened before the layout was saved.
  auto snapshot = views.folderViews.at("/rank");
  snapshot.columns = std::vector<std::string>{"Listi:rank"};
  snapshot.groupByType = true;
  views.namedFolderLayouts.emplace("Priorities", snapshot);
  views.folderViews["/target"] = snapshot;
  views.folderViews["/target"].groupByType = false;

  dialog.SetDefaultMode(Workspace::einn,1);
  views.ApplyDialog(dialog.Save());
  restored.Load(views.Save());
  check(restored.PaneMode(0)==MillerMode && restored.PaneMode(1)==0 &&
        restored.folderViews["/remembered"].mode==MillerMode,
        "column pane and folder overrides persist independently of defaults");
  const auto &named = restored.namedFolderLayouts.at("Priorities");
  check(named.sorting && !named.sorting->ascending && named.sortAttribute == "Listi:rank" &&
        named.columns == snapshot.columns && named.groupByType && !restored.folderViews.at("/target").groupByType,
        "named layout survives a stale preferences dialog and reload; its applied folder copy is independent");
  const auto sizeSort = restored.folderViews.at("/size").sorting;
  const auto dateSort = restored.folderViews.at("/date").sorting;
  check(sizeSort && sizeSort->column == 1 && !sizeSort->ascending &&
        dateSort && dateSort->column == 2 && dateSort->ascending &&
        !restored.folderViews.at("/remembered").sorting,
        "remembered folder sorting is independent; mode-only records have no sort override");
  check(restored.folderViews.at("/size").columns == columns &&
        restored.folderViews.at("/date").columns &&
        restored.folderViews.at("/date").columns->empty() &&
        !restored.folderViews.at("/remembered").columns,
        "visible attributes round-trip independently of sort; empty differs from legacy inheritance");
  check(restored.folderViews.at("/size").groupByType && !restored.folderViews.at("/date").groupByType &&
        !restored.folderViews.at("/remembered").groupByType,
        "file type grouping round-trips per folder without changing legacy or other folder defaults");
  const auto &rankView = restored.folderViews.at("/rank");
  check(rankView.sorting && !rankView.sorting->ascending &&
        rankView.sortAttribute == "Listi:rank",
        "custom sort restores the BFS key and direction without retaining a native slot");
  restored.workspace=Workspace::einn;
  check(restored.PaneMode(0)==1, "custom Einn default survives restart");
  restored.SetPaneMode(0,2);
  dialog=restored;
  dialog.SetDefaultMode(Workspace::einn,3);
  restored.ApplyDialog(dialog.Save());
  check(!restored.HasPaneMode(0) && restored.PaneMode(0)==3 &&
        restored.folderViews["/remembered"].mode==MillerMode,
        "changing a default updates its panes without removing folder choices");
  BMessage oldView;
  oldView.AddInt32("leftMode", 2);
  restored.Load(oldView);
  restored.workspace=Workspace::einn;
  check(restored.PaneMode(0)==2 && restored.PaneMode(1)==0,
        "upgrade preserves a legacy explicit icon choice");
  for(float size:{std::numeric_limits<float>::quiet_NaN(),std::numeric_limits<float>::infinity(),-1.f,7.f,41.f}) {
    BMessage m;m.AddFloat("fontSize",size);live.Load(m);
    check(live.font.Size()==12,"invalid persisted font safely defaults to 12");
  }
  for(float size:{8.f,12.f,40.f}) {
    BMessage m;m.AddFloat("fontSize",size);live.Load(m);
    check(live.font.Size()==size,"valid font boundaries preserved");
  }
  std::cout<<checks<<" checks, "<<failures<<" failures\n";
  return failures?1:0;
}
