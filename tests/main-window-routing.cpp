// SPDX-License-Identifier: MIT
// Exercise the actual window and menu without writing real user preferences.
#include "../src/ArchiveActions.h"
#include "../src/Common.h"
#include "../src/FunctionButtonBank.h"
#include "../src/ImagePreview.h"
#include "../src/InspectorEditor.h"
#include "../src/FileClipboard.h"
#include "../src/FolderTabs.h"
#include "../src/FolderPlayer.h"
#include "../src/FolderHistory.h"
#include "../src/HistorySettings.h"
#include "../src/MainWindow.h"
#include "../src/MainWindowMenu.h"
#include "../src/Pane.h"
#include "../src/UnavailableVolume.h"
#include "../src/PanelTools.h"
#include "../src/PaneSidebar.h"
#include "../src/SavedPlaces.h"
#include "../src/SavedSearches.h"
#include "../src/TerminalPanel.h"
#include "../src/WindowKeyFilter.h"
#include "../src/WorkspaceSplit.h"
#include "../src/WorkspaceEditor.h"
#include <Alert.h>
#include <Application.h>
#include <Button.h>
#include <ColumnListView.h>
#include <ColumnTypes.h>
#include <GridLayout.h>
#include <GridView.h>
#include <Layout.h>
#include <LayoutItem.h>
#include <MenuBar.h>
#include <MessageFilter.h>
#include <MenuField.h>
#include <MenuItem.h>
#include <NodeMonitor.h>
#include <SeparatorItem.h>
#include <StringView.h>
#include <TextControl.h>
#include <TextView.h>
#include <Window.h>
#include <List.h>
#include <ListView.h>
#include <StringItem.h>
#include <atomic>
#include <cassert>
#include <cerrno>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <mutex>
#include <stdexcept>
#include <sys/stat.h>
#include <unistd.h>

// Fail reads only on the disposable checksum fixture; direct permission bits
// are not a reliable way to force I/O failure when running as Haiku's user.
static std::atomic<dev_t> manifestInputDevice{-1};
static std::atomic<ino_t> unreadableManifestInput{0};
extern "C" ssize_t __real_read(int, void *, size_t);
extern "C" ssize_t __wrap_read(int fd, void *bytes, size_t count) {
  const ino_t inode = unreadableManifestInput.load();
  struct stat st;
  if (inode && !fstat(fd, &st) && st.st_dev == manifestInputDevice.load() && st.st_ino == inode) {
    errno = EIO;
    return -1;
  }
  return __real_read(fd, bytes, count);
}

// Inject a different fixture identity at a UI message boundary, never by
// replacing a live directory. Both fixture directories stay in place.
class FixtureFolderIdentity : public BMessageFilter {
public:
  FixtureFolderIdentity(uint32 what, const char *field, int64 before, int64 after)
      : BMessageFilter(what), field(field), before(before), after(after) {}
  filter_result Filter(BMessage *message, BHandler **) override {
    assert(message->GetInt64(field, -1) == before);
    assert(message->ReplaceInt64(field, after) == B_OK);
    seen = true;
    return B_DISPATCH_MESSAGE;
  }
  bool seen = false;
private:
  const char *field;
  int64 before, after;
};

// Use fixture settings without touching the user's configuration. The worker
// still opens the native history store and counts its saved points.
static std::mutex historySettingsMutex;
static BMessage historySettings;

extern "C" BMessage __wrap__ZN5Listi19ReadHistorySettingsEv() {
  const std::lock_guard lock(historySettingsMutex);
  return historySettings;
}

static void SetHistorySettings(const BMessage &settings) {
  const std::lock_guard lock(historySettingsMutex);
  historySettings = settings;
}

// Inspect actual native menu rows, not FindItem alone: its recursive search
// could hide a duplicate or find a command in the wrong menu.
static void CollectActions(BMenu &menu, std::map<uint32, BMenuItem *> &found) {
  assert(menu.CountItems() > 0);
  bool previousSeparator = true;
  for (int32 i = 0; i < menu.CountItems(); ++i) {
    auto *item = menu.ItemAt(i);
    if (dynamic_cast<BSeparatorItem *>(item)) {
      assert(!previousSeparator && i + 1 < menu.CountItems());
      previousSeparator = true;
      continue;
    }
    previousSeparator = false;
    if (auto *sub = item->Submenu())
      CollectActions(*sub, found);
    else {
      assert(item->Message());
      assert(found.emplace(item->Message()->what, item).second);
    }
  }
}

static void CheckMenuPlacement() {
  auto *window = new BWindow(BRect(0, 0, 560, 400), "Menu placement",
                             B_TITLED_WINDOW, 0);
  auto *bar = new MainWindowMenu();
  window->AddChild(bar);
  auto verify = [&](const std::map<uint32, bool> &overrides) {
    for (const char *name : {"Files", "Listi"}) {
      auto *root = bar->FindItem(name)->Submenu();
      std::map<uint32, BMenuItem *> found;
      CollectActions(*root, found);
      for (const auto &spec : Listi::MenuCommands()) {
        if (strcmp(name, spec.menu))
          continue;
        auto it = found.find(spec.command);
        assert(it != found.end());
        auto *item = it->second;
        assert(item->Target() == window);
        const auto choice = overrides.find(spec.command);
        const bool direct = choice == overrides.end() ? spec.defaultDirect : choice->second;
        assert((item->Menu() == root) == direct);
        if (!direct)
          assert(!strcmp(item->Menu()->Name(), spec.group));
        uint32 modifiers;
        assert(std::toupper(item->Shortcut(&modifiers)) == std::toupper(spec.shortcut));
        assert((modifiers & ~B_COMMAND_KEY) == spec.modifiers);
        if (spec.shortcut)
          assert(window->HasShortcut(spec.shortcut, spec.modifiers | B_COMMAND_KEY));
        found.erase(it);
      }
      assert(found.empty());
    }
  };

  verify({});
  // Before grouping: 47 Files and 25 Listi first-level choices excluding
  // separators. Even counting all rows, the new defaults must be shorter.
  assert(bar->FindItem("Files")->Submenu()->CountItems() < 47);
  assert(bar->FindItem("Listi")->Submenu()->CountItems() < 25);
  auto *link = bar->FindItem(kCreateLink);
  assert(link && !strcmp(link->Menu()->Name(), "File tools"));
  uint32 modifiers;
  assert(std::toupper(link->Shortcut(&modifiers)) == 'L' && (modifiers & B_SHIFT_KEY));

  bar->SetFileActions(0, false, false, false, "Undo test move", 813, "", 0);
  bar->SetTransferDirection(nullptr);
  std::map<uint32, bool> choices{{kCreateLink, true}, {kUndoFileAction, false},
                                 {kPreferences, false}, {kCopy, true}};
  bar->SetMenuPlacement(choices);
  verify(choices);
  auto *files = bar->FindItem("Files")->Submenu();
  assert(files->FindItem(kCreateLink)->Menu() == files);
  auto *undo = files->FindItem(kUndoFileAction);
  assert(undo->IsEnabled() && !strcmp(undo->Label(), "Undo test move") &&
         undo->Message()->GetInt64("displayedHistoryStep", 0) == 813);
  assert(!files->FindItem(kCopy)->IsEnabled());
  assert(!files->FindItem(kClipboardSaveText)->IsEnabled());

  // Fully promoted and fully grouped layouts must not leave empty groups
  // or separators. Returning to defaults moves the link back to its group.
  for (bool direct : {true, false}) {
    for (const auto &spec : Listi::MenuCommands())
      choices[spec.command] = direct;
    bar->SetMenuPlacement(choices);
    verify(choices);
  }
  bar->SetMenuPlacement({});
  verify({});
  assert(files->FindItem("Create symbolic link...") == link);
  assert(!strcmp(link->Menu()->Name(), "File tools"));

  auto *rename = files->FindItem(kRename);
  rename->SetShortcut('J', B_COMMAND_KEY | B_SHIFT_KEY);
  bar->SetMenuPlacement({{kRename, false}, {kCreateLink, true}});
  assert(files->FindItem("Create symbolic link...") == link && link->Menu() == files);
  assert(files->FindItem(kRename) == rename && rename->Menu() != files);
  assert(window->HasShortcut('J', B_COMMAND_KEY | B_SHIFT_KEY));
  assert(!window->HasShortcut('R', B_COMMAND_KEY));
  window->Quit();
}

// Run this step on the real browser looper. MouseDown starts Haiku's native
// menu tracking thread; the looper remains locked during the two updates so
// a fast or slow guest cannot close the menu between them.
class TrackedMenuEdit : public BHandler {
public:
  void MessageReceived(BMessage *request) override {
    auto *window = static_cast<BWindow *>(Looper());
    auto *bar = window->KeyMenuBar();
    auto *files = bar->FindItem("Files")->Submenu();
    bar->MouseDown(BPoint(5, 5));
    Preferences original, first, latest;
    first.menuPlacement[kCreateLink] = true;
    latest.menuPlacement[kProperties] = true;
    auto firstEdit = first.SharedChanges(&original);
    auto nextEdit = latest.SharedChanges(&first);
    window->MessageReceived(&firstEdit);
    assert(files->FindItem(kCreateLink)->Menu() != files);
    window->MessageReceived(&nextEdit);
    assert(files->FindItem(kProperties)->Menu() != files);
    request->SendReply(B_REPLY);
  }
};

static void CheckPlacementDuringTracking() {
  auto *window = CreateMainWindow(Preferences{}, {}, {}, false, {}, false);
  TrackedMenuEdit edit;
  window->AddHandler(&edit);
  BMessenger target(&edit);
  window->Show();
  BMessage start('tmEd'), reply;
  assert(target.SendMessage(&start, &reply, 3000000, 3000000) == B_OK && reply.what == B_REPLY);
  const bigtime_t deadline = system_time() + 5000000;
  while (true) {
    assert(window->Lock());
    auto *bar = window->KeyMenuBar();
    auto *files = bar->FindItem("Files")->Submenu();
    if (files->FindItem(kProperties)->Menu() == files) {
      assert(files->FindItem(kCreateLink)->Menu() != files);
      window->RemoveHandler(&edit);
      window->Quit();
      return;
    }
    // Dismiss, never invoke an item. The owner must process Haiku's own
    // menus-ended notification before the new placement is observable.
    const char escape = B_ESCAPE;
    bar->KeyDown(&escape, 1);
    window->Unlock();
    assert(system_time() < deadline);
    snooze(20000);
  }
}

// Play is a sibling of the grid. Child insertion order is not layout order.
static BGridView *ActionGrid(BView &bank) {
  for (int32 i = 0; i < bank.CountChildren(); ++i)
    if (auto *view = dynamic_cast<BGridView *>(bank.ChildAt(i)))
      return view;
  return nullptr;
}

static void CheckFunctionButtons() {
  MainWindowMenu menu;
  auto *recovery = menu.FindItem(kReviewRecovery);
  assert(recovery && std::string(recovery->Label()) == "Review interrupted operations…");
  Listi::FunctionButtonBank bank(menu);
  auto *fallbackItem = menu.FindItem("Function actions");
  assert(fallbackItem && fallbackItem->Submenu());
  auto *fallback = fallbackItem->Submenu();

  auto grid = [&]() { return ActionGrid(bank); };
  auto button = [&](int32 index, uint32 action, const char *label) {
    assert(grid());
    auto *control = dynamic_cast<BButton *>(grid()->ChildAt(index));
    assert(control && std::string(control->Label()) == label);
    assert(control->Message()->what == action);
    assert(fallback->ItemAt(index)->Message()->what == action);
  };

  const std::vector<int32> actions = {2, -1, 7, 99, 1};
  bank.SetActions(actions, false);
  assert(!bank.IsCompact());
  assert(grid() && grid()->CountChildren() == 3 && fallback->CountItems() == 3);
  button(0, kCopy, "Copy [Shift+C]");
  button(1, kNone, "None");
  button(2, kEdit, "Edit [E]");
  assert(std::string(fallback->ItemAt(0)->Label()) == "Copy to other panel");

  bank.SetActions(actions, true);
  assert(bank.IsCompact());
  button(0, kCopy, "Copy");
  button(1, kNone, "None");
  button(2, kEdit, "Edit");
  bank.SetDestination("←", "/boot/home/Downloads");
  button(0, kCopy, "Copy ← Downloads");
  bank.SetDestination("→", "/other/Downloads");
  button(0, kCopy, "Copy → Downloads");
  bank.SetActions({}, true);
  assert(grid() && grid()->CountChildren() == 0 && fallback->CountItems() == 0);
}

static void CheckToolPlacement(BWindow *window) {
  auto *top = window->FindView("top workspace tools");
  auto *bottom = window->FindView("bottom workspace tools");
  auto *bank = window->FindView("workspace action buttons");
  assert(!window->FindView("panel transfer target"));
  assert(top && bottom && bank && bank->Parent() == bottom);
  BTextControl *command = nullptr;
  for (int32 i = 0; auto *child = bottom->ChildAt(i); ++i) {
    auto *field = dynamic_cast<BTextControl *>(child);
    if (field && field->Label() && std::string(field->Label()) == "Command:") command = field;
  }
  assert(command);
  // A dock also owns optional selection actions and custom toolbar containers;
  // they must occupy no visible space in this default layout.
  auto checkDock = [&](BView *dock) {
    for (int32 i = 0; auto *child = dock->ChildAt(i); ++i) {
      if (child != bank && child != command)
        assert(child->IsHidden(child));
    }
  };
  command->SetText("echo retained draft");
  for (bool above : {true, false}) {
    WorkspaceLayout layout;
    layout.bankTop = layout.commandTop = above;
    layout.command = true;
    layout.fullActionButtons = true;
    layout.actionButtons = {2};
    BMessage apply(kApplyWorkspaceEditor), saved, profiles;
    layout.Archive(saved);
    apply.AddMessage("layout", &saved);
    apply.AddMessage("profiles", &profiles);
    window->MessageReceived(&apply);
    auto *target = above ? top : bottom;
    auto *empty = above ? bottom : top;
    checkDock(target);
    checkDock(empty);
    assert(bank->Parent() != empty && command->Parent() != empty);
    assert(target->GetLayout()->ItemAt(0)->View() == bank && bank->Parent() == target &&
           command->Parent() == target);
    assert(std::string(command->Text()) == "echo retained draft");
    assert(!command->IsHidden(target) && !target->IsHidden(target));
    assert(empty->IsHidden(empty));
  }

  auto *menu = static_cast<BMenuBar *>(window->FindView("menu"));
  auto *toggle = menu->FindItem(kToggleBank);
  auto *full = menu->FindItem(kToggleFullBank);
  auto *fallback = menu->FindItem("Function actions");
  assert(full && full->IsEnabled() && full->IsMarked());
  BMessage compact(kToggleFullBank);
  window->MessageReceived(&compact);
  assert(!full->IsMarked());
  auto *compactGrid = ActionGrid(*bank);
  assert(compactGrid && compactGrid->CountChildren() == 5);
  auto *play = dynamic_cast<BButton *>(bank->FindView("selection play"));
  assert(play && play->Parent() == bank && play->Message() &&
         play->Message()->what == Listi::kFolderPlay);
  auto *layout = bank->GetLayout();
  assert(layout && layout->CountItems() == 2 &&
         layout->ItemAt(0)->View() == compactGrid && layout->ItemAt(1)->View() == play);
  const uint32 expected[] = {kView, kCopy, kMove, kRename, kMkdir};
  auto *cells = compactGrid->GridLayout();
  const int32 columns = cells->CountColumns();
  assert(columns == 5 || columns == 3);
  for (int32 i = 0; i < 5; ++i) {
    auto *cell = cells->ItemAt(i % columns, i / columns);
    auto *button = cell ? dynamic_cast<BButton *>(cell->View()) : nullptr;
    assert(button && button->Message() && button->Message()->what == expected[i]);
  }
  assert(toggle && fallback && toggle->IsEnabled() && toggle->IsMarked());
  assert(!bank->IsHidden(bank) && !fallback->IsEnabled());
  BMessage notice(kInlineNotice);
  notice.AddString("error", "Non-blocking file error");
  window->MessageReceived(&notice);
  assert(!window->FindView("question") && !bank->IsHidden(bank));
  BMessage prompt(Listi::kTabRename);
  window->MessageReceived(&prompt);
  assert(bank->IsHidden(bank) && !command->IsHidden(command));
  assert(!bottom->IsHidden(bottom) && toggle->IsMarked() && !fallback->IsEnabled());
  BMessage cancel(kInlineCancel);
  window->MessageReceived(&cancel);
  assert(!bank->IsHidden(bank));

  auto selectWorkspace = [&](Workspace workspace) {
    BMessage change(kWorkspace);
    change.AddInt32("workspace", int32(workspace));
    window->MessageReceived(&change);
  };
  BMessage hideBank(kToggleBank);
  window->MessageReceived(&compact);
  assert(full->IsMarked());
  window->MessageReceived(&hideBank);
  assert(!toggle->IsMarked() && bank->IsHidden(bank));
  assert(!full->IsEnabled() && !full->IsMarked());
  window->MessageReceived(&compact); // A stale menu command must not change the saved mode.
  selectWorkspace(Workspace::askr);
  assert(!toggle->IsEnabled() && !full->IsEnabled() && command->IsHidden(command));
  assert(bottom->IsHidden(bottom));
  selectWorkspace(Workspace::smidja);
  assert(toggle->IsEnabled() && toggle->IsMarked() && !command->IsHidden(command));
  assert(full->IsEnabled() && full->IsMarked());
  selectWorkspace(Workspace::tviskipt);
  assert(!full->IsEnabled());
  assert(toggle->IsEnabled() && !toggle->IsMarked() && bank->IsHidden(bank));
  assert(std::string(command->Text()) == "echo retained draft");
  window->MessageReceived(&hideBank);
  assert(full->IsEnabled() && full->IsMarked());
}

static void CheckWorkspaceSplit(Listi::WorkspaceSplit &split, BView *first) {
  auto *inspector = &split.Inspector();
  auto near = [](float a, float b) { return std::fabs(a - b) < 0.0001f; };

  WorkspaceLayout layout;
  layout.panelsStacked = true;
  layout.splitWeights[0] = 0.3f;
  layout.splitWeights[1] = 0.5f;
  layout.splitWeights[2] = 0.2f;
  split.PlaceInspector(true, layout.splitWeights[2]);
  split.ApplyGeometry(layout, false, 0);
  assert(split.Orientation() == B_VERTICAL);
  assert(split.IsCollapsible(0) && !split.IsCollapsible(1) &&
         !split.IsCollapsible(2));
  assert(near(split.ItemWeight(0), 0.2f));
  assert(near(split.ItemWeight(1), 0.3f));
  assert(near(split.ItemWeight(2), 0.5f));

  split.SetInspectorVisible(false);
  assert(inspector->IsHidden(inspector));
  split.SetItemWeight(1, 0.6f, true);
  split.SetItemWeight(2, 0.4f, true);
  split.RememberWeights(layout, false);
  assert(near(layout.splitWeights[0], 0.48f));
  assert(near(layout.splitWeights[1], 0.32f));
  assert(near(layout.splitWeights[2], 0.2f));

  layout.workspace = Workspace::einn;
  split.ApplyGeometry(layout, false, 1);
  assert(split.Spacing() == 0 && split.SplitterSize() == 0);
  split.SetInspectorVisible(true);
  split.SetPaneVisible(0, false);
  split.ApplyGeometry(layout, true, 1);
  assert(split.Spacing() > 0 && split.SplitterSize() > 0);
  assert(!inspector->IsHidden(inspector) && first->IsHidden(first));
  assert(near(split.ItemWeight(0), 0.48f));
  split.RememberWeights(layout, true);
  assert(near(layout.splitWeights[2], 0.2f));
}

static void CheckFloatingInspector(BApplication &app) {
  char directory[] = "/tmp/Listi-floating-inspector-XXXXXX";
  assert(mkdtemp(directory));
  const auto root = std::filesystem::canonical(directory);
  const std::string first = (root / "first.txt").string();
  const std::string second = (root / "second.txt").string();
  const std::string content = "Second file\n";
  std::ofstream(first) << "First file\n";
  std::ofstream(second) << content;
  Preferences prefs;
  prefs.workspace = Workspace::tviskipt;
  prefs.SetPreview(true);
  BrowserRequest request;
  request.path = root.string();
  auto *browser = CreateMainWindow(prefs, {}, {}, false, {}, false, request);
  auto *other = CreateMainWindow(prefs, {}, {}, false, {}, false, request);
  BMessenger owner(browser), independent(other);
  browser->Show();
  other->Show();
  auto with = [](const BMessenger &target, auto check) {
    if (target.LockTargetWithTimeout(500000) != B_OK)
      return false;
    BLooper *looper = nullptr;
    target.Target(&looper);
    const bool result = check(*static_cast<BWindow *>(looper));
    looper->Unlock();
    return result;
  };
  auto wait = [](auto check, const char *label) {
    const auto until = system_time() + 8000000;
    while (!check()) {
      if (system_time() >= until) {
        fprintf(stderr, "FAIL %s\n", label);
        std::exit(1);
      }
      snooze(20000);
    }
    printf("PASS %s\n", label);
  };
  auto select = [&](const BMessenger &target, const char *name) {
    return with(target, [&](BWindow &window) {
      auto *panel = dynamic_cast<Listi::PanelTools *>(window.FindView("first panel tools"));
      if (!panel || !panel->Files().LocationValid() || panel->Files().IsScanning())
        return false;
      panel->Files().MatchPattern(name, true);
      return !panel->Files().SelectedPath().empty();
    });
  };
  auto find = [&](const char *title) {
    for (int32 i = 0; i < app.CountWindows(); ++i) {
      auto *window = app.WindowAt(i);
      if (window && window->Title() && std::string(window->Title()) == title)
        return BMessenger(window);
    }
    return BMessenger{};
  };
  auto workspace = [&] {
    BMessage request(B_GET_PROPERTY), reply;
    request.AddSpecifier("Workspace");
    if (owner.SendMessage(&request, &reply, 1000000, 1000000) != B_OK)
      return std::string{};
    return std::string(reply.GetString("result", ""));
  };
  ImagePreview *original = nullptr;
  wait([&] { return select(owner, "first.txt") && with(owner, [&](BWindow &window) {
    original = dynamic_cast<ImagePreview *>(window.FindView("inspector"));
    return original && !original->IsHidden();
  }); }, "browser exposes a docked Inspector");
  assert(owner.SendMessage(Listi::kDetachInspector) == B_OK);
  BMessenger floating;
  wait([&] {
    floating = find("Listi: Inspector");
    return with(floating, [&](BWindow &window) {
      return window.FindView("inspector") == original && original->File() == first;
    });
  }, "detach the same Inspector and preview the browser selection");
  assert(with(floating, [&](BWindow &window) {
    window.ResizeTo(640, 460);
    return window.Bounds().Width() == 640 && window.Bounds().Height() == 460;
  }));
  assert(owner.SendMessage(kQuickView) == B_OK);
  std::string observedWorkspace;
  wait([&] {
    observedWorkspace = workspace();
    return !observedWorkspace.empty();
  }, "owner answers the workspace query after Quick view");
  assert(observedWorkspace == WorkspaceName(Workspace::tviskipt));
  wait([&] { return with(owner, [&](BWindow &window) {
    auto *right = window.FindView("second panel tools");
    return right && !right->IsHidden() && !window.FindView("inspector");
  }); }, "Quick view keeps both panels docked and raises the floating Inspector");
  wait([&] { return select(owner, "second.txt") && select(independent, "first.txt"); },
       "change selections in both browsers");
  wait([&] { return with(floating, [&](BWindow &) { return original->File() == second; }); },
       "Inspector follows its owner, not the other browser");
  assert(owner.SendMessage(kEdit) == B_OK);
  BTextView *body = nullptr;
  wait([&] { return with(floating, [&](BWindow &window) {
    body = dynamic_cast<BTextView *>(window.FindView("editor text"));
    if (!body)
      return false;
    body->Insert("Unsaved draft ");
    return original->HasEditor();
  }); }, "Edit opens the Inspector's embedded editor while floating");
  BMessage change(kWorkspace);
  change.AddInt32("workspace", int32(Workspace::smidja));
  assert(owner.SendMessage(&change) == B_OK);
  wait([&] { return workspace() == WorkspaceName(Workspace::smidja) &&
    with(floating, [&](BWindow &window) { return window.FindView("editor text") == body; });
  }, "Smiðja keeps the detached Inspector and its draft");
  assert(!InspectorEditorsAllowQuit());
  assert(owner.SendMessage(B_QUIT_REQUESTED) == B_OK);
  wait([&] {
    return with(find("Cannot close Listi"), [&](BWindow &window) {
      auto *alert = dynamic_cast<BAlert *>(&window);
      return owner.IsValid() && alert && alert->ButtonAt(0)->Invoke() == B_OK;
    });
  }, "dirty floating editor blocks closing its owner and remains open");
  assert(independent.SendMessage(B_QUIT_REQUESTED) == B_OK);
  wait([&] { return !independent.IsValid() && floating.IsValid(); },
       "dirty floating editor does not block an unrelated browser from closing");
  assert(floating.SendMessage(B_QUIT_REQUESTED) == B_OK);
  wait([&] { return !floating.IsValid() && with(owner, [&](BWindow &window) {
    auto *editorText = dynamic_cast<BTextView *>(window.FindView("editor text"));
    return window.FindView("inspector") == original && editorText == body &&
           std::string(editorText->Text()).find("Unsaved draft ") != std::string::npos;
  }); }, "closing the floating window redocks the same unsaved draft");
  assert(owner.SendMessage(Listi::kDetachInspector) == B_OK);
  wait([&] {
    floating = find("Listi: Inspector");
    return with(floating, [&](BWindow &window) {
      if (window.FindView("editor text") != body)
        return false;
      body->SetText(content.c_str());
      return true;
    });
  }, "detach the existing draft again without creating another Inspector");
  assert(InspectorEditorsAllowQuit());
  assert(owner.SendMessage(B_QUIT_REQUESTED) == B_OK);
  wait([&] { return !owner.IsValid() && !floating.IsValid(); },
       "closing the clean owner also closes its detached Inspector");
  assert(unlink(first.c_str()) == 0 && unlink(second.c_str()) == 0 && rmdir(directory) == 0);
}

static void CheckWindowCLIQuit(BApplication &app) {
  char temp[] = "/tmp/Listi-cli-quit-XXXXXX";
  assert(mkdtemp(temp));
  const auto root = std::filesystem::canonical(temp);
  const std::string left = (root / "owner-left").string();
  const std::string right = (root / "owner-right").string();
  const std::string independent = (root / "survivor-left").string();
  for (const auto &folder : {left, right, independent})
    assert(std::filesystem::create_directory(folder));
  Preferences prefs;
  prefs.workspace = Workspace::tviskipt;
  auto *window = CreateMainWindow(prefs, {}, {}, false, {}, false);
  auto *other = CreateMainWindow(prefs, {}, {}, false, {}, false);
  auto pane = [](BWindow &browser, int side) -> Pane & {
    auto *panel = dynamic_cast<Listi::PanelTools *>(browser.FindView(
        side == 0 ? "first panel tools" : "second panel tools"));
    assert(panel && panel->Current() == Listi::PanelPage::Files);
    return panel->Files();
  };
  pane(*window, 0).Navigate(left.c_str());
  pane(*window, 1).Navigate(right.c_str());
  pane(*other, 0).Navigate(independent.c_str());
  auto startCLI = [](BWindow &owner, uint32 action, int lister) {
    BMessage open(action);
    open.AddInt32("terminal lister", lister);
    assert(owner.PostMessage(&open) == B_OK);
  };
  BMessenger owner(window), survivor(other), detached;
  window->Show();
  other->Show();
  auto wait = [&](const char *step, auto condition) {
    for (int i = 0; i < 250; ++i) {
      if (condition()) {
        fprintf(stderr, "PASS CLI quit: %s\n", step);
        return;
      }
      snooze(20000);
    }
    fprintf(stderr, "FAIL CLI quit: %s\n", step);
    for (auto target : {owner, detached, survivor}) {
      if (target.LockTargetWithTimeout(500000) != B_OK) {
        fprintf(stderr, "  window missing or busy\n");
        continue;
      }
      BLooper *looper = nullptr;
      target.Target(&looper);
      auto &browser = *static_cast<BWindow *>(looper);
      auto *notice = dynamic_cast<BTextView *>(browser.FindView("operation attention text"));
      fprintf(stderr, "  %s; notice=%s\n", browser.Title(), notice ? notice->Text() : "");
      for (int side : {0, 1}) {
        auto *cli = dynamic_cast<Listi::TerminalPanel *>(browser.FindView(Listi::TerminalName(side)));
        if (cli)
          fprintf(stderr, "    %s active=%d visible=%d start='%s'\n", cli->Name(),
                  cli->Active(), !cli->IsHidden(), cli->StartFolder().c_str());
      }
      looper->Unlock();
    }
    assert(false && "Timed out waiting for CLI quit state");
  };
  auto ready = [&](BWindow &browser, int side, const std::string &path) {
    if (browser.LockWithTimeout(500000) != B_OK)
      return false;
    auto &files = pane(browser, side);
    const bool ok = files.Path() == path && files.LocationValid() && !files.IsScanning();
    browser.Unlock();
    return ok;
  };
  wait("fixture folders are listed in all three Files panes", [&] {
    return ready(*window, 0, left) && ready(*window, 1, right) && ready(*other, 0, independent);
  });
  // Keep the original concurrent starts on independent window loopers.
  startCLI(*window, Listi::kLeftCLI, 0);
  startCLI(*window, Listi::kShowFloatingTerminal, 1);
  startCLI(*other, Listi::kLeftCLI, 0);

  auto findWindow = [&](const std::string &title) {
    for (int32 i = 0; i < app.CountWindows(); ++i) {
      auto *candidate = app.WindowAt(i);
      if (!candidate)
        continue;
      BMessenger target(candidate);
      if (target.LockTargetWithTimeout(0) != B_OK)
        continue;
      const bool matches = candidate->Title() && title == candidate->Title();
      candidate->Unlock();
      if (matches)
        return target;
    }
    return BMessenger{};
  };
  auto hasCLI = [](BMessenger target, int lister, const std::string &folder) {
    if (target.LockTargetWithTimeout(500000) != B_OK)
      return false;
    BLooper *looper = nullptr;
    target.Target(&looper);
    auto &browser = *static_cast<BWindow *>(looper);
    auto *terminal = dynamic_cast<Listi::TerminalPanel *>(
        browser.FindView(Listi::TerminalName(lister)));
    const bool active = terminal && terminal->Active() && !terminal->IsHidden() &&
                        terminal->StartFolder() == folder;
    looper->Unlock();
    return active;
  };
  wait("owner left shell active and visible in owner-left", [&] { return hasCLI(owner, 0, left); });
  wait("owner right shell detached from Tab 1 in owner-right", [&] {
    detached = findWindow(std::string(Listi::TerminalName(1)) + " | Tab 1: owner-right");
    return hasCLI(detached, 1, right);
  });
  wait("independent left shell active and visible in survivor-left", [&] {
    return hasCLI(survivor, 0, independent);
  });

  auto withTabs = [](BMessenger target, auto action) {
    if (target.LockTargetWithTimeout(500000) != B_OK)
      return false;
    BLooper *looper = nullptr;
    target.Target(&looper);
    auto &browser = *static_cast<BWindow *>(looper);
    auto *panel = dynamic_cast<Listi::PanelTools *>(browser.FindView("first panel tools"));
    const bool result = panel && action(browser, panel->FolderBar());
    looper->Unlock();
    return result;
  };
  int64 activeTab = -1;
  assert(withTabs(owner, [&](BWindow &browser, Listi::FolderTabs &tabs) {
    const auto background = tabs.ActiveId();
    for (int i = 0; i < 12; ++i) {
      BMessage duplicate(Listi::kTabDuplicate);
      duplicate.AddInt32("pane", 0);
      browser.MessageReceived(&duplicate);
    }
    activeTab = tabs.ActiveId();
    BMessage close(Listi::kTabClose);
    close.AddInt32("pane", 0);
    close.AddInt64("tab", background);
    browser.MessageReceived(&close);
    return tabs.Count() == 12 && tabs.CanReopen() && tabs.ActiveId() == activeTab;
  }));
  const auto tabsIntact = [&](BWindow &, Listi::FolderTabs &tabs) {
    return tabs.Count() == 12 && tabs.CanReopen() && tabs.ActiveId() == activeTab;
  };
  assert(hasCLI(owner, 0, left) && hasCLI(detached, 1, right) && hasCLI(survivor, 0, independent));
  puts("Tab overflow and background close leave docked and detached CLIs active");

  for (int answer : {0, 1}) {
    assert(owner.SendMessage(B_QUIT_REQUESTED) == B_OK);
    BMessenger alert;
    wait(answer == 0 ? "Cancel dialog presented" : "Confirm dialog presented", [&] {
      alert = findWindow("Close CLI sessions?");
      return alert.IsValid();
    });
    assert(alert.LockTargetWithTimeout(500000) == B_OK);
    BLooper *looper = nullptr;
    alert.Target(&looper);
    auto *dialog = dynamic_cast<BAlert *>(looper);
    assert(dialog && dialog->DefaultButton() == dialog->ButtonAt(0));
    assert(std::string(dialog->ButtonAt(answer)->Label()) ==
           (answer == 0 ? "Cancel" : "Close CLI and window"));
    assert(dialog->ButtonAt(answer)->Invoke() == B_OK);
    looper->Unlock();
    wait(answer == 0 ? "Cancel dialog dismissed" : "Confirm dialog dismissed", [&] { return !alert.IsValid(); });
    if (answer == 0) {
      assert(hasCLI(owner, 0, left) && hasCLI(detached, 1, right) && hasCLI(survivor, 0, independent));
      assert(withTabs(owner, tabsIntact));
    }
  }
  wait("confirmed owner and detached window closed", [&] { return !owner.IsValid() && !detached.IsValid(); });
  assert(hasCLI(survivor, 0, independent));
  assert(other->Lock());
  other->Quit();
  for (const auto &folder : {left, right, independent, root.string()})
    assert(rmdir(folder.c_str()) == 0);
  puts("Window quit: Cancel preserves CLIs; confirm closes this window's CLIs only");
}

int main(int argc, char **argv) {
  BApplication app("application/x-vnd.Listi-MainWindowRoutingTest");
  CheckMenuPlacement();
  CheckPlacementDuringTracking();
  CheckFunctionButtons();
  auto *window = CreateMainWindow(Preferences{}, BMessenger{}, {}, false, {}, false);
  CheckToolPlacement(window);
  auto *menu = dynamic_cast<BMenuBar *>(window->FindView("menu"));
  assert(menu);
  auto item = [&](uint32 action) {
    auto *entry = menu->FindItem(action);
    assert(entry);
    return entry;
  };
  uint32 quickModifiers, archiveModifiers;
  const char quick = item(kQuickView)->Shortcut(&quickModifiers);
  const char archive = item(kCreateArchive)->Shortcut(&archiveModifiers);
  assert(std::toupper(quick) == 'P' && (quickModifiers & B_SHIFT_KEY));
  assert(std::toupper(archive) != 'P' || quickModifiers != archiveModifiers);

  auto send = [&](uint32 what) {
    BMessage message(what);
    window->MessageReceived(&message);
  };
  auto workspace = [&](Workspace value) {
    BMessage message(kWorkspace);
    message.AddInt32("workspace", static_cast<int32>(value));
    window->MessageReceived(&message);
  };
  // Exercise the installed common filter, not a standalone key mapping.
  Listi::WindowKeyFilter *keys = nullptr;
  auto *filters = window->CommonFilterList();
  for (int32 i = 0; filters && i < filters->CountItems(); ++i) {
    auto *filter = static_cast<BMessageFilter *>(filters->ItemAt(i));
    if ((keys = dynamic_cast<Listi::WindowKeyFilter *>(filter)))
      break;
  }
  assert(keys);
  auto key = [&](BView *focus, const char *bytes, int32 modifiers) {
    focus->MakeFocus();
    auto *targetView = window->CurrentFocus();
    auto *ancestor = targetView;
    while (ancestor && ancestor != focus)
      ancestor = ancestor->Parent();
    assert(ancestor == focus);
    BMessage message(B_KEY_DOWN);
    message.AddString("bytes", bytes);
    message.AddInt32("modifiers", modifiers);
    BHandler *target = targetView;
    return keys->Filter(&message, &target);
  };
  auto *files = window->FindView("files");
  auto *filter = dynamic_cast<BTextControl *>(window->FindView("filter"));
  assert(files && filter);
  assert(key(files, "d", B_COMMAND_KEY) == B_DISPATCH_MESSAGE);
  assert(key(filter->TextView(), "d", B_COMMAND_KEY) == B_SKIP_MESSAGE);
  assert(key(filter->TextView(), "f", B_COMMAND_KEY) == B_DISPATCH_MESSAGE);
  assert(item(kSelectPattern)->IsEnabled());
  assert(item(kSwitch)->IsEnabled() && item(kCopy)->IsEnabled());
  send(kQuickView);
  assert(item(kQuickView)->IsMarked() && !item(kSwitch)->IsEnabled());
  workspace(Workspace::einn);
  assert(!item(kQuickView)->IsMarked() && !item(kSwitch)->IsEnabled());
  assert(!item(kCopy)->IsEnabled() && !item(kMove)->IsEnabled());
  workspace(Workspace::askr);
  assert(item(kSwitch)->IsEnabled() && !item(kSame)->IsEnabled());
  assert(std::string(item(kSwitch)->Label()) == "Switch tree/list focus");
  workspace(Workspace::smidja);
  assert(item(kSwitch)->IsEnabled() && item(kSame)->IsEnabled());
  assert(std::string(item(kSwitch)->Label()) == "Switch panel");
  auto *left = dynamic_cast<Listi::PanelTools *>(window->FindView("first panel tools"));
  auto *right = dynamic_cast<Listi::PanelTools *>(window->FindView("second panel tools"));
  assert(left && right);
  using Page = Listi::PanelPage;
  auto *original = left->Page(Page::Files);
  auto *leftPane = static_cast<Pane *>(original);
  auto *rightPane = static_cast<Pane *>(right->Page(Page::Files));
  const SidebarMode originalRight = rightPane->Sidebar();
  auto changeSidebar = [&](SidebarMode mode) {
    BMessage change(kSidebarMode);
    change.AddInt32("mode", static_cast<int32>(mode));
    leftPane->MessageReceived(&change);
  };
  Listi::SavedPlaces places;
  places.Add("Home shortcut", "/boot/home");
  leftPane->SetPlaces(places, true);
  changeSidebar(SidebarMode::Favorites);
  auto *sidebar = leftPane->FindView("navigation sidebar");
  auto *favorites = dynamic_cast<BListView *>(leftPane->FindView("favorite destinations"));
  assert(sidebar && favorites && !favorites->IsHidden(sidebar));
  auto *shortcut = dynamic_cast<BStringItem *>(favorites->ItemAt(0));
  assert(shortcut && std::string(shortcut->Text()) == "Home shortcut");
  changeSidebar(SidebarMode::Shelf);
  auto *shelf = leftPane->FindView("sidebar shelf");
  assert(shelf && !shelf->IsHidden(sidebar) && favorites->IsHidden(sidebar));
  changeSidebar(SidebarMode::Hidden);
  assert(sidebar->IsHidden(sidebar) && leftPane->SidebarCanBeRestored());
  BMessage restore(kRestoreSidebar);
  leftPane->MessageReceived(&restore);
  assert(leftPane->Sidebar() == SidebarMode::Shelf && !shelf->IsHidden(sidebar));
  assert(rightPane->Sidebar() == originalRight);
  auto *tabs = left->FindView("panel tabs");
  assert(tabs && tabs->IsHidden(tabs));
  auto select = [&](Page page) {
    BMessage change(Listi::kPanelPage);
    change.AddInt32("pane", 0);
    change.AddInt32("page", static_cast<int32>(page));
    window->MessageReceived(&change);
  };
  send(kSearch);
  auto *search = left->Page(Page::Search);
  assert(search && left->Current() == Page::Search && !tabs->IsHidden(tabs));
  auto *query = dynamic_cast<BTextControl *>(search->FindView("search expression"));
  assert(query);
  query->SetText("left-only");
  auto *toolClose = dynamic_cast<BButton *>(tabs->FindView("close panel tool"));
  assert(toolClose && toolClose->IsEnabled());
  BMessage staleToolClose(*toolClose->Message());
  select(Page::Files);
  assert(left->Page(Page::Files) == original && left->Current() == Page::Files);
  send(kSearch);
  window->MessageReceived(&staleToolClose);
  assert(left->Page(Page::Search) == search && left->Current() == Page::Search);
  assert(std::string(query->Text()) == "left-only");
  send(kSwitch);
  send(kSearch);
  auto *rightSearch = right->Page(Page::Search);
  assert(rightSearch && rightSearch != search);
  auto *rightQuery = dynamic_cast<BTextControl *>(rightSearch->FindView("search expression"));
  assert(rightQuery && std::string(rightQuery->Text()).empty());
  rightQuery->SetText("right-only");
  assert(std::string(query->Text()) == "left-only");
  send(kSwitch);
  BMessage currentClose(*toolClose->Message());
  window->MessageReceived(&currentClose);
  BMessage close(Listi::kClosePanelPage);
  close.AddInt32("pane", 0);
  assert(!left->Page(Page::Search) && left->Current() == Page::Files);
  assert(tabs->IsHidden(tabs));
  send(kQuickView);
  assert(right->Current() == Page::Preview && left->Page(Page::Files) == original);
  send(kQuickView);
  assert(right->Current() == Page::Files && right->Page(Page::Search) == rightSearch);
  assert(std::string(rightQuery->Text()) == "right-only");
  // A tool may close immediately, before the result list's first draw.
  for (int i = 0; i < 12; ++i) {
    send(kSearch);
    window->MessageReceived(&close);
    assert(!left->Page(Page::Search));
  }
  // The Inspector's Edit action must not point at a selection on a hidden Files tab.
  char temp[] = "/boot/home/Listi-inspector-routing-XXXXXX";
  assert(mkdtemp(temp));
  const std::string file = std::string(temp) + "/visible.txt";
  assert(std::ofstream(file) << "visible selection");
  // Create both folders before navigation installs its monitor. Only the
  // explicit navigation below should invalidate the pattern preview.
  const auto otherFolder = std::string(temp) + "/elsewhere";
  assert(mkdir(otherFolder.c_str(), 0700) == 0);
  const auto marker = otherFolder + "/another.zip";
  const char emptyZip[22] = {'P', 'K', 5, 6};
  auto writeArchive = [&] {
    assert(std::ofstream(marker, std::ios::binary).write(emptyZip, sizeof(emptyZip)));
  };
  writeArchive();
  auto *pane = static_cast<Pane *>(original);
  pane->Navigate(temp);
  window->Show();
  assert(window->Lock());
  auto waitFor = [&](auto condition, std::function<void()> onTimeout = {}) {
    for (int i = 0; i < 200 && !condition(); ++i) {
      window->Unlock();
      snooze(25000);
      assert(window->Lock());
    }
    const bool ready = condition();
    if (!ready && onTimeout) onTimeout();
    assert(ready);
  };
  waitFor([&] { return !pane->IsScanning(); });
  {
    auto *history = dynamic_cast<BButton *>(pane->FindView("history indicator"));
    assert(history);
    const std::string folder = pane->Path();
    char storePath[] = "/boot/home/Listi-history-routing-XXXXXX";
    assert(mkdtemp(storePath));
    {
      const Listi::HistoryStore store(folder, storePath);
      BMessage settings(Listi::kHistoryConfigFormat);
      const auto pair = store.FolderIdentity();
      assert(settings.AddMessage("pair", &pair) == B_OK);
      SetHistorySettings(settings);

      auto refresh = [&] { assert(static_cast<BInvoker *>(item(kRefresh))->Invoke() == B_OK); };
      auto labelIs = [&](const char *label) {
        return !pane->IsScanning() && pane->HasHistoryHint() &&
               std::string(history->Label()) == label;
      };
      refresh();
      waitFor([&] { return labelIs("History · No versions yet…"); });
      const std::atomic_bool cancel{false};
      store.Save(cancel);
      refresh();
      waitFor([&] { return labelIs("History (1)…"); });

      store.Save(cancel);
      refresh();
      refresh();
      waitFor([&] { return labelIs("History (2)…"); });
      assert(folder == pane->Path());
      SetHistorySettings(BMessage());
      refresh();
      waitFor([&] { return !pane->HasHistoryHint() && !pane->IsScanning(); });
    }
    assert(std::filesystem::remove_all(storePath) > 0);
  }
  // Invoke the Files menu after selecting each fixture in the actual pane.
  {
    char hexRoot[] = "/boot/home/Listi-hex-routing-XXXXXX";
    assert(mkdtemp(hexRoot));
    std::string bytes(255, 'a');
    bytes += std::string("\x7e\0\xff!", 4);
    for (const char *name : {"sample.txt", "sample"}) {
      std::ofstream output(std::string(hexRoot) + "/" + name, std::ios::binary);
      assert(output.write(bytes.data(), bytes.size()));
    }
    pane->Navigate(hexRoot);
    waitFor([&] { return !pane->IsScanning(); });
    for (const char *name : {"sample.txt", "sample"}) {
      assert(pane->MatchPattern(name, true) == 1);
      auto *hexAction = menu->FindItem("View as hex");
      assert(hexAction && hexAction->Message()->what == kHexView && hexAction->IsEnabled());
      assert(static_cast<BInvoker *>(hexAction)->Invoke() == B_OK);
      BWindow *viewer = nullptr;
      const std::string title = std::string("Hex view: ") + name;
      waitFor([&] {
        for (int32 i = 0; i < app.CountWindows(); ++i) {
          auto *candidate = app.WindowAt(i);
          if (candidate && candidate->Title() == title)
            viewer = candidate;
        }
        return viewer != nullptr;
      });
      assert(viewer->Lock());
      auto *hex = dynamic_cast<BTextView *>(viewer->FindView("hex bytes"));
      auto *next = dynamic_cast<BButton *>(viewer->FindView("hex next"));
      auto *previous = dynamic_cast<BButton *>(viewer->FindView("hex previous"));
      auto *position = dynamic_cast<BStringView *>(viewer->FindView("hex position"));
      assert(hex && !hex->IsEditable() && next && previous && position);
      const std::string first = hex->Text();
      assert(first.find("00000000000000F0") != std::string::npos &&
             first.find("|aaaaaaaaaaaaaaa~|") != std::string::npos);
      assert(!previous->IsEnabled() && next->IsEnabled() && next->Invoke() == B_OK);
      viewer->Unlock();
      waitFor([&] {
        assert(viewer->Lock());
        bool done = !next->IsEnabled();
        viewer->Unlock();
        return done;
      });
      assert(viewer->Lock());
      const std::string last = hex->Text();
      assert(last.find("0000000000000100  00 FF 21 ") == 0 &&
             last.find("|..!|") != std::string::npos);
      assert(std::string(position->Text()) == "Bytes 256 to 258 of 259");
      assert(previous->IsEnabled() && previous->Invoke() == B_OK);
      viewer->Unlock();
      waitFor([&] {
        assert(viewer->Lock());
        bool done = first == hex->Text();
        viewer->Unlock();
        return done;
      });
      assert(viewer->Lock());
      viewer->Quit();
      std::ifstream original(std::string(hexRoot) + "/" + name, std::ios::binary);
      assert(std::string(std::istreambuf_iterator<char>(original), {}) == bytes);
    }
    pane->Navigate(temp);
    waitFor([&] { return !pane->IsScanning(); });
    assert(std::filesystem::remove_all(hexRoot) == 3);
    puts("Files > View as hex reads both pages without changing text or extensionless files");
  }
  {
    char root[] = "/boot/home/Listi-checksum-routing-XXXXXX";
    assert(mkdtemp(root));
    const std::string folder = root, manifest = folder + "/checksums.sha256";
    const std::map<std::string, std::string> files = {
        {"empty selected", ""}, {"changed selected", "123456789"}, {"missing selected", "present"},
        {"unreadable selected", "read fault"}, {"unselected", "untouched"}};
    for (const auto &file : files)
      assert(std::ofstream(folder + "/" + file.first) << file.second);
    auto read = [](const std::string &path) {
      std::ifstream stream(path, std::ios::binary);
      assert(stream);
      return std::string(std::istreambuf_iterator<char>(stream), {});
    };
    pane->Navigate(root);
    waitFor([&] { return !pane->IsScanning(); });
    assert(pane->MatchPattern("* selected", true) == 4);
    auto invoke = [&](uint32 action, const char *title) {
      auto trace = [&](const char *stage) {
        fprintf(stderr, "Manifest %s: action=0x%08x title=%s folder=%s enabled=%d scanning=%d revision=%lld selected:",
                stage, unsigned(action), title, pane->Path(), item(action)->IsEnabled(),
                pane->IsScanning(), (long long)pane->SelectionRevision());
        for (const auto &path : pane->Selected()) fprintf(stderr, " [%s]", path.c_str());
        fprintf(stderr, "\n");
      };
      trace("invoke");
      assert(static_cast<BInvoker *>(item(action))->Invoke() == B_OK);
      BWindow *dialog = nullptr;
      waitFor([&] {
        for (int32 i = 0; i < app.CountWindows(); ++i) {
          auto *candidate = app.WindowAt(i);
          if (candidate && !strcmp(candidate->Title(), title)) dialog = candidate;
        }
        return dialog != nullptr;
      }, [&] { trace("timeout"); });
      return dialog;
    };
    // The dialog has frozen its inputs. Leave the watched folder before
    // writing there; re-enter it to select from the new directory snapshot.
    auto leaveManifestFolder = [&] {
      pane->Navigate(temp);
      waitFor([&] { return !pane->IsScanning() && !strcmp(pane->Path(), temp); });
    };
    auto createManifest = [&](uint32 action, const char *title, const std::string &targetPath) {
      BWindow *create = invoke(action, title);
      leaveManifestFolder();
      assert(create->Lock());
      auto *save = dynamic_cast<BButton *>(create->FindView("manifest run"));
      auto *destination = dynamic_cast<BTextControl *>(create->FindView("manifest path"));
      auto *summary = dynamic_cast<BStringView *>(create->FindView("manifest status"));
      assert(save && destination && summary && destination->Text() == targetPath);
      assert(static_cast<BInvoker *>(save)->Invoke() == B_OK);
      create->Unlock();
      waitFor([&] {
        assert(create->Lock());
        const bool done = !strcmp(summary->Text(), "Saved manifest for 4 files.");
        create->Unlock();
        return done;
      });
      assert(create->Lock());
      create->Quit();
    };
    createManifest(kCreateChecksumManifest, "Create SHA-256 manifest", manifest);
    pane->Navigate(root);
    waitFor([&] { return !pane->IsScanning() && pane->MatchPattern("* selected", false) == 4; });
    assert(pane->MatchPattern("* selected", true) == 4);
    const std::string sfvPath = folder + "/checksums.sfv";
    createManifest(kCreateSfvManifest, "Create SFV manifest", sfvPath);
    const std::string sfvBytes = read(sfvPath);
    assert(sfvBytes.find("changed selected CBF43926\n") != std::string::npos &&
           sfvBytes.find("empty selected 00000000\n") != std::string::npos &&
           sfvBytes.find("unselected") == std::string::npos);
    const std::string saved = read(manifest);
    assert(saved.find("unselected") == std::string::npos);
    for (const auto &file : files)
      if (file.first != "unselected") assert(saved.find(file.first) != std::string::npos);
    pane->Navigate(root);
    waitFor([&] { return !pane->IsScanning() && pane->MatchPattern("checksums.sha256", false) == 1; });
    assert(pane->MatchPattern("checksums.sha256", true) == 1);
    auto *verify = invoke(kVerifyChecksumManifest, "Verify SHA-256 manifest");
    auto statusIs = [&](const char *expected) {
      assert(verify->Lock());
      auto label = dynamic_cast<BStringView *>(verify->FindView("manifest status"));
      const bool equal = label && !strcmp(label->Text(), expected);
      verify->Unlock();
      return equal;
    };
    waitFor([&] { return statusIs("Verified: all 4 entries match."); });
    leaveManifestFolder();
    assert(std::ofstream(folder + "/changed selected") << "modified");
    assert(!unlink((folder + "/missing selected").c_str()));
    struct stat bad;
    assert(!stat((folder + "/unreadable selected").c_str(), &bad));
    manifestInputDevice.store(bad.st_dev);
    unreadableManifestInput.store(bad.st_ino);
    assert(verify->Lock());
    auto again = dynamic_cast<BButton *>(verify->FindView("manifest run"));
    assert(again && static_cast<BInvoker *>(again)->Invoke() == B_OK);
    verify->Unlock();
    waitFor([&] { return statusIs("Not verified: 1 of 4 entries match."); });
    unreadableManifestInput.store(0);
    assert(verify->Lock());
    const auto checkResultsAndClose = [&] {
      auto table = dynamic_cast<BColumnListView *>(verify->FindView("manifest rows"));
      assert(table && table->CountRows() == 4);
      std::map<std::string, std::string> observed;
      for (int i = 0; i < table->CountRows(); ++i) {
        auto *row = table->RowAt(i);
        observed[static_cast<BStringField *>(row->GetField(0))->String()] =
            static_cast<BStringField *>(row->GetField(1))->String();
      }
      const std::map<std::string, std::string> expected = {
          {"empty selected", "Match"}, {"changed selected", "Changed"},
          {"missing selected", "Missing"}, {"unreadable selected", "Unreadable"}};
      assert(observed == expected);
      verify->Quit();
    };
    checkResultsAndClose();
    pane->Navigate(root);
    waitFor([&] { return !pane->IsScanning() && pane->MatchPattern("checksums.sfv", false) == 1; });
    assert(pane->MatchPattern("checksums.sfv", true) == 1);
    unreadableManifestInput.store(bad.st_ino);
    verify = invoke(kVerifySfvManifest, "Verify SFV manifest");
    waitFor([&] { return statusIs("Not verified: 1 of 4 entries match."); });
    unreadableManifestInput.store(0);
    assert(verify->Lock());
    checkResultsAndClose();
    assert(read(sfvPath) == sfvBytes);
    puts("Files menu creates and verifies SFV CRC-32 for selected files: match, changed, missing, unreadable");
    assert(read(manifest) == saved && read(folder + "/empty selected").empty() &&
           read(folder + "/changed selected") == "modified" &&
           read(folder + "/unreadable selected") == "read fault" &&
           read(folder + "/unselected") == "untouched" &&
           access((folder + "/missing selected").c_str(), F_OK) != 0);
    // Set up this input outside the watched checksum folder before opening it.
    // A late refresh from the checksum writes must not consume the split selection.
    const std::string pieces = folder + "/split-fixture";
    assert(std::filesystem::create_directory(pieces));
    const std::string source = pieces + "/piece source";
    // Write outside the watched source folder so Split cannot schedule a
    // refresh between selecting the parts manifest and dispatching Combine.
    const std::string set = folder + "/piece source.parts";
    const std::string bytes("ab\0cdEFGH", 9), joined = folder + "/piece result";
    assert(std::ofstream(source, std::ios::binary).write(bytes.data(), bytes.size()));
    pane->Navigate(pieces.c_str());
    waitFor([&] { return !pane->IsScanning() && pane->MatchPattern("piece source", false) == 1; });
    assert(pane->MatchPattern("piece source", true) == 1);
    auto *splitFile = invoke(kSplitFile, "Split file");
    assert(splitFile->Lock());
    auto *size = dynamic_cast<BTextControl *>(splitFile->FindView("part size"));
    auto *splitButton = dynamic_cast<BButton *>(splitFile->FindView("manifest run"));
    auto *destination = dynamic_cast<BTextControl *>(splitFile->FindView("manifest path"));
    assert(size && splitButton && destination && destination->Text() == source + ".parts");
    destination->SetText(set.c_str());
    size->SetText("4");
    assert(static_cast<BInvoker *>(splitButton)->Invoke() == B_OK);
    splitFile->Unlock();
    auto waitStatus = [&](BWindow *dialog, const char *value) {
      waitFor([&] {
        assert(dialog->Lock());
        auto *label = dynamic_cast<BStringView *>(dialog->FindView("manifest status"));
        const bool done = label && !strcmp(label->Text(), value);
        dialog->Unlock();
        return done;
      });
    };
    waitStatus(splitFile, "Saved 3 parts and manifest.listi-parts.");
    assert(splitFile->Lock());
    splitFile->Quit();
    assert(read(set + "/part-00001") == bytes.substr(0, 4));
    assert(read(set + "/part-00002") == bytes.substr(4, 4));
    assert(read(set + "/part-00003") == bytes.substr(8));
    pane->Navigate(set.c_str());
    waitFor([&] { return !pane->IsScanning() && pane->MatchPattern("manifest.listi-parts", false) == 1; });
    assert(pane->MatchPattern("manifest.listi-parts", true) == 1);
    auto *combine = invoke(kCombineParts, "Combine file parts");
    assert(combine->Lock());
    auto *joinButton = dynamic_cast<BButton *>(combine->FindView("manifest run"));
    destination = dynamic_cast<BTextControl *>(combine->FindView("manifest path"));
    assert(joinButton && destination);
    destination->SetText(joined.c_str());
    assert(static_cast<BInvoker *>(joinButton)->Invoke() == B_OK);
    combine->Unlock();
    waitStatus(combine, "Saved new file. Combined SHA-256 matches the original.");
    assert(combine->Lock());
    combine->Quit();
    assert(read(joined) == bytes && read(source) == bytes);
    puts("Files menu splits a binary file into three parts and combines its manifest into one new verified file");
    pane->Navigate(temp);
    waitFor([&] { return !pane->IsScanning(); });
    assert(std::filesystem::remove_all(folder) == 15);
    puts("Files menu creates a selection-only SHA-256 manifest and checks match, changed, missing and read failure without writes");
  }
  assert(pane->MatchPattern("visible.txt", true) == 1);
  // Haiku can resolve /tmp through an alias when loading the folder.
  const auto selected = pane->Selected();
  assert(selected == std::vector<std::string>{
                         std::string(pane->Path()) + "/visible.txt"});
  workspace(Workspace::tviskipt);
  const std::string previousRight = rightPane->Path();
  char compareTarget[] = "/tmp/listi-compare-routing-XXXXXX";
  assert(mkdtemp(compareTarget));
  const std::string compareMarker = std::string(compareTarget) + "/another.zip";
  assert(std::filesystem::copy_file(marker, compareMarker));
  rightPane->Navigate(compareTarget);
  waitFor([&] { return !rightPane->IsScanning(); });
  // Invoke the actual routing controls on the opposite side from the
  // previous source. Neither opening nor leaving the tool is a folder visit.
  const int32 beforeRecent = app.CountWindows();
  for (auto *host : {right, left}) {
    auto *other = host == right ? left : right;
    const auto priorPage = other->Current();
    const std::string originalPath = host->Files().Path();
    const std::string otherPath = other->Files().Path();
    const auto otherSelection = other->Files().Selected();
    if (host == right) {
      auto *go = dynamic_cast<BMenuField *>(host->Files().FindView("go"));
      auto *entry = go ? go->Menu()->FindItem("Recently modified") : nullptr;
      assert(entry && static_cast<BInvoker *>(entry)->Invoke() == B_OK);
    } else {
      auto *entry = dynamic_cast<BButton *>(host->Files().FindView("recently modified"));
      assert(entry && entry->Invoke() == B_OK);
    }
    waitFor([&] {
      auto *view = host->FindView("recently modified view");
      return view && !view->IsHidden() && view->FindView("flat results");
    });
    assert(app.CountWindows() == beforeRecent);
    assert(other->Current() == priorPage && otherPath == other->Files().Path());
    auto *back = dynamic_cast<BButton *>(host->FindView("back to folder"));
    assert(back && back->Invoke() == B_OK);
    waitFor([&] { return host->Current() == Page::Files; });
    assert(originalPath == host->Files().Path() && otherPath == other->Files().Path());
    assert(other->Files().Selected() == otherSelection);
  }
  auto *goRight = dynamic_cast<BMenuField *>(rightPane->FindView("go"));
  auto *separate = goRight ? goRight->Menu()->FindItem("Recently modified in separate window") : nullptr;
  assert(separate && static_cast<BInvoker *>(separate)->Invoke() == B_OK);
  BWindow *recentWindow = nullptr;
  waitFor([&] {
    for (int32 i = 0; i < app.CountWindows(); ++i) {
      auto *candidate = app.WindowAt(i);
      if (candidate && !strcmp(candidate->Title(), "Recently modified")) {
        recentWindow = candidate;
        return true;
      }
    }
    return false;
  });
  assert(app.CountWindows() == beforeRecent + 1);
  assert(left->Current() == Page::Files && right->Current() == Page::Files);
  assert(recentWindow->Lock());
  recentWindow->Quit();
  puts("Recently modified opens and returns in either lister; the separate command opens only a window");
  for (int focus = 0; focus < 2; ++focus) {
    send(kCompareFolders);
    BWindow *dialog = nullptr;
    for (int32 i = 0; i < app.CountWindows(); ++i) {
      auto *candidate = app.WindowAt(i);
      if (candidate && !strcmp(candidate->Title(), "Listi: Compare folders"))
        dialog = candidate;
    }
    assert(dialog && dialog->Lock());
    auto *leftPath = dynamic_cast<BTextControl *>(dialog->FindView("compare left"));
    auto *rightPath = dynamic_cast<BTextControl *>(dialog->FindView("compare right"));
    assert(leftPath && std::string(leftPath->Text()) == pane->Path());
    assert(rightPath && std::string(rightPath->Text()) == rightPane->Path());
    BMessage compare('cmqu');
    dialog->MessageReceived(&compare);
    dialog->Unlock();
    waitFor([&] {
      assert(dialog->Lock());
      const bool ready = leftPath->IsEnabled();
      dialog->Unlock();
      return ready;
    });
    assert(dialog->Lock());
    auto *rows = dynamic_cast<BColumnListView *>(dialog->FindView("folder comparison results"));
    auto *detail = dynamic_cast<BTextView *>(dialog->FindView("compare detail"));
    auto *summary = dynamic_cast<BTextView *>(dialog->FindView("compare summary"));
    assert(rows && detail);
    assert(rows->ColumnAt(4)->IsVisible() && summary &&
           std::string(summary->Text()).find("Select missing files to copy left to right.") != std::string::npos);
    int verified = 0;
    for (int32 i = 0; i < rows->CountRows(); ++i) {
      auto *row = rows->RowAt(i);
      const std::string name = static_cast<BStringField *>(row->GetField(0))->String();
      if (name != "visible.txt" && name != "another.zip")
        continue;
      const bool onLeft = name == "visible.txt";
      assert(std::string(static_cast<BStringField *>(row->GetField(1))->String()) ==
             (onLeft ? "Only in left" : "Only in right"));
      const std::string expectedPlan = onLeft ? "Copy candidate" : "Keep on right";
      assert(std::string(static_cast<BStringField *>(row->GetField(4))->String()) == expectedPlan);
      rows->DeselectAll();
      rows->AddToSelection(row);
      BMessage selectedRow('cmse');
      dialog->MessageReceived(&selectedRow);
      const auto expected = onLeft ? "Left: " + file
                                   : "Right: " + std::string(rightPath->Text()) + "/another.zip";
      assert(std::string(detail->Text()).find(expected) != std::string::npos);
      assert(std::string(detail->Text()).find("Left to right plan: " + expectedPlan) != std::string::npos);
      ++verified;
    }
    assert(verified == 2);
    dialog->Quit();
    send(kSwitch);
  }
  rightPane->Navigate(previousRight.c_str());
  waitFor([&] { return !rightPane->IsScanning(); });
  assert(std::filesystem::remove_all(compareTarget) == 2);
  puts("Folder comparison preview keeps paths, rows and details on their physical side with either panel active");
  // Use the actual File view menu in each workspace. A recursive snapshot
  // must replace only the active file list, never open another window.
  for (auto mode : {Workspace::einn, Workspace::askr, Workspace::tviskipt,
                    Workspace::smidja}) {
    workspace(mode);
    for (int index = 0; index < (mode == Workspace::tviskipt ? 2 : 1); ++index) {
      if (index == 1) {
        send(kSwitch);
        rightPane->Navigate(temp);
        waitFor([&] { return !rightPane->IsScanning(); });
      }
      auto *active = index == 0 ? left : right;
      auto *other = index == 0 ? right : left;
      const auto otherPage = other->Current();
      const auto windows = app.CountWindows();
      auto *flat = menu->FindItem("Flat View");
      auto *modeField = dynamic_cast<BMenuField *>(active->FindView("display mode"));
      assert(modeField && modeField->Menu()->FindItem("Flat View"));
      if (index == 1)
        flat = modeField->Menu()->FindItem("Flat View");
      assert(flat && flat->IsEnabled() && static_cast<BInvoker *>(flat)->Invoke() == B_OK);
      waitFor([&] {
        auto *rows = dynamic_cast<BColumnListView *>(active->FindView("flat results"));
        return rows && !rows->IsHidden() && rows->CountRows() == 2;
      });
      assert(app.CountWindows() == windows && other->Current() == otherPage);
      assert(!other->FindView("flat results") && active->Files().IsHidden());
      if (mode == Workspace::tviskipt && index == 0) {
        auto *split = dynamic_cast<Listi::WorkspaceSplit *>(active->Parent());
        assert(split);
        const bool inspectorWasVisible = split->InspectorVisible();
        if (!inspectorWasVisible)
          send(kPreviewToggle);
        assert(split->InspectorVisible());
        auto *filter = dynamic_cast<BTextControl *>(active->FindView("flat filter"));
        assert(filter && filter->ModificationMessage());
        filter->SetText("another");
        assert(window->PostMessage(filter->ModificationMessage(),
                                   filter->Target()) == B_OK);
        auto *rows = static_cast<BColumnListView *>(active->FindView("flat results"));
        waitFor([&] { return rows->CountRows() == 1; });
        rows->SetFocusRow(rows->RowAt(0), true);
        assert(rows->CurrentSelection());
        const auto nestedPath = std::string(active->Files().Path()) + "/elsewhere/another.zip";
        waitFor([&] { return split->Inspector().File() == nestedPath; });

        char copyTarget[] = "/boot/home/Listi-flat-copy-XXXXXX";
        assert(mkdtemp(copyTarget));
        const std::string priorTarget = rightPane->Path();
        rightPane->Navigate(copyTarget);
        waitFor([&] { return !rightPane->IsScanning(); });
        assert(static_cast<BInvoker *>(item(kCopy))->Invoke() == B_OK);
        const std::string copy = std::string(copyTarget) + "/another.zip";
        waitFor([&] {
          char bytes[sizeof(emptyZip)];
          std::ifstream file(copy, std::ios::binary);
          return file.read(bytes, sizeof(bytes)) && !memcmp(bytes, emptyZip, sizeof(bytes)) &&
                 file.peek() == std::ifstream::traits_type::eof();
        });
        assert(access((std::string(copyTarget) + "/visible.txt").c_str(), F_OK) != 0);
        rightPane->Navigate(priorTarget.c_str());
        waitFor([&] { return !rightPane->IsScanning(); });
        assert(unlink(copy.c_str()) == 0 && rmdir(copyTarget) == 0);

        const auto newFile = otherFolder + "/another-new.txt";
        assert(std::ofstream(newFile) << "new since the snapshot");
        assert(static_cast<BInvoker *>(item(kRefresh))->Invoke() == B_OK);
        auto *status = static_cast<BStringView *>(active->FindView("flat status"));
        assert(status);
        waitFor([&] {
          return rows->CountRows() == 2 &&
                 std::string(status->Text()) == "2 of 3 files shown. Scan complete.";
        });
        assert(std::string(filter->Text()) == "another");
        assert(!rows->CurrentSelection() && !rows->FocusRow());
        waitFor([&] { return split->Inspector().File().empty(); });
        if (!inspectorWasVisible)
          send(kPreviewToggle);
        assert(unlink(newFile.c_str()) == 0);
      }
      auto *modeFieldFlat = dynamic_cast<BMenuField *>(active->FindView("flat display mode"));
      assert(modeFieldFlat && modeFieldFlat->Menu()->FindItem("Flat View")->IsMarked());
      auto *restore = modeFieldFlat->Menu()->ItemAt(active->Files().CurrentView());
      assert(static_cast<BInvoker *>(restore)->Invoke() == B_OK);
      waitFor([&] { return active->Current() == Page::Files; });
      assert(active->Current() == Page::Files && !active->Files().IsHidden());
      assert(!active->FindView("flat results"));
      // Transfer notifications can reload the underlying pane asynchronously.
      waitFor([&] { return !pane->IsScanning(); });
      assert(pane->Selected() == selected);
      if (index == 1)
        send(kSwitch);
    }
  }
  select(Page::Files);
  send(kPreviewOtherPanel);
  auto *inspect = right->Page(Page::Preview);
  assert(inspect && right->Current() == Page::Preview);
  send(kPreviewOtherPanel);
  assert(right->Page(Page::Preview) == inspect &&
         right->Current() == Page::Preview);
  send(kCreateLink);
  assert(!window->FindView("question"));
  send(kDuplicate);
  const auto *duplicateQuestion = dynamic_cast<BTextView *>(window->FindView("question"));
  assert(duplicateQuestion && std::string(duplicateQuestion->Text()) ==
         "Duplicate: " + file + "\nIn: " + temp);
  send(kInlineCancel);
  auto textVisible = [&] {
    auto *scroll = inspect->FindView("preview scroll");
    return scroll && !scroll->IsHidden();
  };
  waitFor(textVisible);
  send(kSearch);
  assert(left->Current() == Page::Search && !textVisible());
  select(Page::Files);
  waitFor(textVisible);
  BMessage focusPreview(Listi::kPanelPage);
  focusPreview.AddInt32("pane", 1);
  focusPreview.AddInt32("page", static_cast<int32>(Page::Preview));
  auto verifyClose = [&] {
    assert(!right->Page(Page::Preview) && right->Current() == Page::Files);
    assert(pane->Selected() == selected);
    auto *focus = window->CurrentFocus();
    while (focus && focus != pane)
      focus = focus->Parent();
    assert(focus == pane);
  };
  for (uint32 closeCommand : {uint32(kInlineCancel), kQuickView}) {
    window->MessageReceived(&focusPreview);
    send(closeCommand);
    verifyClose();
    send(kPreviewOtherPanel);
    assert(right->Current() == Page::Preview);
  }
  // A tab change away from an embedded draft must honour the editor's answer.
  send(kEdit);
  auto *editor = dynamic_cast<BTextView *>(right->FindView("editor text"));
  assert(editor && std::string(editor->Text()) == "visible selection");
  editor->SetText("unsaved draft");
  BMessage switchTab(Listi::kPanelPage);
  switchTab.AddInt32("pane", 1);
  switchTab.AddInt32("page", static_cast<int32>(Page::Search));
  // Release the owner lock while its document confirmation is running.
  auto answerDocument = [&](const char *answer) {
    window->Unlock();
    BAlert *prompt = nullptr;
    for (int i = 0; i < 250 && !prompt; ++i) {
      for (int32 j = 0; j < app.CountWindows() && !prompt; ++j)
        prompt = dynamic_cast<BAlert *>(app.WindowAt(j));
      if (!prompt)
        snooze(20000);
    }
    assert(prompt && prompt->Lock());
    auto *button = prompt->ButtonAt(std::string(answer) == "Cancel" ? 1 : 0);
    assert(button && std::string(button->Label()) == answer);
    assert(button->Invoke() == B_OK);
    prompt->Unlock();
    BMessage queryTitle(B_GET_PROPERTY), reply;
    queryTitle.AddSpecifier("Title");
    assert(BMessenger(window).SendMessage(&queryTitle, &reply, 2000000, 2000000) == B_OK);
    assert(window->Lock());
  };
  for (const char *answer : {"Cancel", "Discard"}) {
    assert(window->PostMessage(&switchTab) == B_OK);
    answerDocument(answer);
    if (std::string(answer) == "Cancel") {
      assert(right->Current() == Page::Preview && right->FindView("editor text") == editor);
      assert(std::string(editor->Text()) == "unsaved draft");
    }
  }
  assert(right->Current() == Page::Search && !right->FindView("editor text"));
  assert(pane->Selected() == selected && std::string(rightQuery->Text()) == "right-only");
  std::string onDisk;
  assert(std::getline(std::ifstream(file), onDisk) && onDisk == "visible selection");
  // Edit the selected file in the left pane, not the currently active search tool.
  select(Page::Files);
  send(kPreviewOtherPanel);
  send(kEdit);
  editor = dynamic_cast<BTextView *>(right->FindView("editor text"));
  assert(editor);
  editor->SetText("second unsaved draft");
  auto openCustomization = [&] {
    send(kOpenWorkspaceEditor);
    for (int32 i = 0; i < app.CountWindows(); ++i) {
      auto *dialog = app.WindowAt(i);
      if (dialog && !strcmp(dialog->Title(), "Customize workspace"))
        return BMessenger(dialog);
    }
    return BMessenger();
  };
  auto customization = openCustomization();
  assert(customization.LockTarget());
  auto *draftWindow = dynamic_cast<BWindow *>(customization.Target(nullptr));
  auto *labels = dynamic_cast<BListView *>(draftWindow->FindView("saved profiles"));
  assert(labels && labels->CountItems() == 0);
  auto *nameProfile = dynamic_cast<BTextControl *>(draftWindow->FindView("profile name"));
  assert(nameProfile);
  nameProfile->SetText("Cancellation check");
  BMessage addProfile('wpad'), saveProfile('wsav');
  draftWindow->MessageReceived(&addProfile);
  assert(labels->CountItems() == 1);
  draftWindow->MessageReceived(&saveProfile);
  draftWindow->MessageReceived(&saveProfile); // A queued repeat must not apply twice.
  draftWindow->Unlock();
  answerDocument("Cancel");
  assert(right->FindView("editor text") == editor && std::string(editor->Text()) == "second unsaved draft");
  waitFor([&] {
    if (!customization.LockTarget()) return false;
    const bool kept = !draftWindow->IsHidden() && labels->CountItems() == 1;
    draftWindow->Unlock();
    return kept;
  });
  assert(customization.SendMessage(&saveProfile) == B_OK);
  answerDocument("Discard");
  waitFor([&] { return !customization.IsValid(); });
  customization = openCustomization();
  assert(customization.LockTarget());
  draftWindow = dynamic_cast<BWindow *>(customization.Target(nullptr));
  labels = dynamic_cast<BListView *>(draftWindow->FindView("saved profiles"));
  assert(labels && labels->CountItems() == 1 &&
         !strcmp(dynamic_cast<BStringItem *>(labels->ItemAt(0))->Text(), "Cancellation check"));
  draftWindow->Quit();
  puts("Workspace save cancellation retains both drafts; retry applies one profile");
  BMessage closePreview(Listi::kClosePanelPage);
  closePreview.AddInt32("pane", 1);
  window->MessageReceived(&focusPreview);
  window->MessageReceived(&closePreview);
  verifyClose();

  select(Page::Files);
  workspace(Workspace::einn);
  waitFor([&] { return !pane->IsScanning(); });
  assert(pane->MatchPattern("visible.txt", true) == 1);
  send(kPreviewOtherPanel);
  assert(item(kQuickView)->IsMarked());
  send(kPreviewOtherPanel);
  assert(item(kQuickView)->IsMarked());
  send(kCloseQuickView);
  send(kCloseQuickView);
  assert(!item(kQuickView)->IsMarked());
  assert(pane->Selected() == selected);
  waitFor([&] { return !rightPane->IsScanning(); });
  const std::string sourcePath = pane->Path();
  const std::string destinationPath = rightPane->Path();
  BMessenger windowScript(window);
  window->Unlock();
  auto property = [&](uint32 command, const char *name, status_t expected,
                      const char *data = nullptr) {
    BMessage request(command), reply;
    assert(request.AddSpecifier(name) == B_OK);
    if (data)
      assert(request.AddString("data", data) == B_OK);
    assert(windowScript.SendMessage(&request, &reply, 1000000, 1000000) == B_OK);
    assert(reply.what == B_REPLY && reply.GetInt32("error", B_ERROR) == expected);
    return reply;
  };
  assert(std::string(property(B_GET_PROPERTY, "Workspace", B_OK)
                         .GetString("result", "")) == WorkspaceName(Workspace::einn));
  assert(std::string(property(B_GET_PROPERTY, "SourcePath", B_OK)
                         .GetString("result", "")) == sourcePath);
  assert(std::string(property(B_GET_PROPERTY, "DestinationPath", B_OK)
                         .GetString("result", "")) == destinationPath);
  assert(property(B_GET_PROPERTY, "PathReady", B_OK).GetBool("result", false));
  assert(!property(B_GET_PROPERTY, "Busy", B_OK).GetBool("result", true));
  property(B_SET_PROPERTY, "Busy", B_NOT_ALLOWED);
  property(B_SET_PROPERTY, "SourcePath", B_BAD_VALUE);
  property(B_SET_PROPERTY, "DestinationPath", B_OK, temp);
  assert(window->Lock());
  waitFor([&] { return !rightPane->IsScanning(); });
  assert(sourcePath == rightPane->Path());
  // A delayed confirmation must use the folder where the question was opened.
  const auto elsewhere = sourcePath + "/elsewhere";
  Listi::SavedPlaces bookmarks;
  bookmarks.Add("Original", sourcePath);
  bookmarks.Add("Elsewhere", elsewhere);
  pane->SetPlaces(bookmarks, true);
  auto *go = dynamic_cast<BMenuField *>(pane->FindView("go"));
  assert(go);
  auto *firstPlace = go->Menu()->FindItem("Original");
  auto *nextPlace = go->Menu()->FindItem("Elsewhere");
  assert(firstPlace && firstPlace->IsMarked() && nextPlace && !nextPlace->IsMarked());
  // A folder change updates selection without replacing the command object.
  assert(firstPlace->Message()->AddBool("identity probe", true) == B_OK);
  auto promptButton = [&](const char *label) -> BButton * {
    auto *question = window->FindView("question");
    if (!question)
      return nullptr;
    auto *prompt = question->Parent();
    auto *buttons = prompt->ChildAt(prompt->CountChildren() - 1);
    for (int32 i = 0; i < buttons->CountChildren(); ++i) {
      auto *button = dynamic_cast<BButton *>(buttons->ChildAt(i));
      if (button && std::string(button->Label()) == label)
        return button;
    }
    return nullptr;
  };

  // A pattern preview must not authorize replacing a new folder's selection,
  // even when the pattern still matches entries there.
  send(kSelectPattern);
  auto *preview = promptButton("Preview");
  assert(preview && preview->Invoke() == B_OK);
  waitFor([&] { return promptButton("Select") != nullptr; });
  pane->Navigate(elsewhere.c_str());
  waitFor([&] { return !pane->IsScanning(); });
  assert(pane->MatchPattern("*", false) == 1 && pane->Selected().empty());
  auto *applyPattern = promptButton("Select");
  assert(applyPattern && applyPattern->Invoke() == B_OK);
  auto *paneStatus = dynamic_cast<BTextView *>(pane->FindView("status"));
  assert(paneStatus);
  waitFor([&] {
    return std::string(paneStatus->Text()) ==
           "Panel contents changed. Start Select by pattern again.";
  });
  assert(pane->Selected().empty());
  // The window lock keeps monitor notifications queued. Simulate a file
  // replaced after the scan but before its selected row is acted on.
  assert(pane->MatchPattern("another.zip", true) == 1);
  auto archiveDialog = [&](const char *title) -> BWindow * {
    for (int32 i = 0; i < app.CountWindows(); ++i) {
      auto *candidate = app.WindowAt(i);
      if (candidate && candidate->Title() && !std::strcmp(candidate->Title(), title))
        return candidate;
    }
    return nullptr;
  };
  send(kCreateArchive);
  auto *create = archiveDialog("Listi: Create archive");
  assert(create && create->Lock());
  create->Quit();
  {
    Listi::ArchiveActions actions;
    actions.ShowAddPicker(*pane, BMessenger(window));
  }
  send(kDelete);
  waitFor([&] { return promptButton("Move to Trash"); });
  send(kInlineCancel);
  assert(!promptButton("Move to Trash"));
  const auto originalMarker = marker + ".original";
  assert(rename(marker.c_str(), originalMarker.c_str()) == 0);
  writeArchive();
  // The fixture's BApplication does not dispatch service errors; independently
  // check that no earlier question can block the following commands.
  assert(!window->FindView("question"));
  send(kDelete);
  assert(!promptButton("Move to Trash"));
  assert(!window->FindView("question"));
  send(kDuplicate);
  assert(!promptButton("Duplicate"));
  assert(!window->FindView("question"));
  send(kCreateArchive);
  assert(!archiveDialog("Listi: Create archive"));
  send(kExtractArchive);
  assert(!archiveDialog("Listi: Extract archive"));
  Listi::ArchiveActions actions;
  auto refusesReplacement = [&](auto open) {
    try {
      open();
    } catch (const std::runtime_error &error) {
      return std::string(error.what()).find("selected entry was replaced") !=
             std::string::npos;
    }
    return false;
  };
  for (bool extract : {false, true})
    assert(refusesReplacement([&] {
      actions.ShowJobWindow(extract, *pane, *rightPane, BMessenger(window));
    }));
  assert(refusesReplacement([&] {
    actions.ShowAddPicker(*pane, BMessenger(window));
  }));
  assert(access(originalMarker.c_str(), F_OK) == 0);
  assert(unlink(originalMarker.c_str()) == 0);
  assert(unlink(marker.c_str()) == 0);
  pane->Navigate(sourcePath.c_str());
  waitFor([&] { return !pane->IsScanning(); });
  firstPlace = go->Menu()->FindItem("Original");
  assert(firstPlace && firstPlace->IsMarked());

  struct stat displayedFolder, alternateFolder;
  assert(stat(sourcePath.c_str(), &displayedFolder) == 0);
  assert(stat(elsewhere.c_str(), &alternateFolder) == 0);
  assert(displayedFolder.st_dev == alternateFolder.st_dev &&
         displayedFolder.st_ino != alternateFolder.st_ino);
  auto *recentEvents = dynamic_cast<BListView *>(window->FindView("recent events"));
  auto *attention = dynamic_cast<BTextView *>(window->FindView("operation attention text"));
  assert(recentEvents && attention);
  // Exercise the same selection, inline prompt and queue as the Rename action.
  for (const bool directory : {false, true}) {
    const std::string oldLeaf = directory ? "ui-folder" : "ui-file";
    const std::string newLeaf = oldLeaf + "-renamed";
    const auto original = std::filesystem::path(sourcePath) / oldLeaf;
    const auto renamed = original.parent_path() / newLeaf;
    if (directory)
      assert(std::filesystem::create_directory(original));
    assert(std::ofstream(directory ? original / "child" : original) << "rename payload");
    pane->Reload();
    waitFor([&] { return !pane->IsScanning() && pane->MatchPattern(oldLeaf.c_str(), true) == 1; });
    send(kRename);
    auto *accept = promptButton("Rename");
    assert(accept && !promptButton("Replace"));
    auto *question = window->FindView("question")->Parent();
    BTextControl *name = nullptr;
    for (int32 i = 0; i < question->CountChildren() && !name; ++i)
      name = dynamic_cast<BTextControl *>(question->ChildAt(i));
    assert(name && oldLeaf == name->Text());
    name->SetText(newLeaf.c_str());
    assert(accept->Invoke() == B_OK);
    waitFor([&] { return std::filesystem::exists(renamed); });
    assert(!std::filesystem::exists(original));
    std::string payload;
    std::ifstream contents(directory ? renamed / "child" : renamed);
    assert(std::getline(contents, payload) && payload == "rename payload");
    contents.close();
    if (directory)
      assert(std::filesystem::remove(renamed / "child"));
    assert(std::filesystem::remove(renamed));
  }
  fprintf(stderr, "PASS local file and folder rename through inline prompt and queue\n");
  struct GuardCase { uint32 command, acceptance; const char *button, *name; };
  for (const auto &test : {GuardCase{kNewFile, kNameAccepted, "Create file", "New file"},
                           GuardCase{kMkdir, kNameAccepted, "Create folder", "New folder"},
                           GuardCase{kCreateLink, 'nacc', "Relative link", "visible.txt link"}}) {
    auto assertAbsent = [&] {
      for (const auto &folder : {sourcePath, elsewhere}) {
        struct stat entry;
        assert(lstat((folder + "/" + test.name).c_str(), &entry) < 0 && errno == ENOENT);
      }
    };
    FixtureFolderIdentity scan(kScanDone, "folderNode", displayedFolder.st_ino, alternateFolder.st_ino);
    pane->AddFilter(&scan);
    pane->Reload();
    waitFor([&] { return scan.seen && !pane->IsScanning(); });
    assert(pane->RemoveFilter(&scan));
    assert(pane->MatchPattern("visible.txt", true) == 1);
    send(test.command);
    assert(!window->FindView("question"));
    assertAbsent();
    pane->Reload();
    waitFor([&] { return !pane->IsScanning(); });
    assert(pane->MatchPattern("visible.txt", true) == 1);
    send(test.command);
    auto *accept = promptButton(test.button);
    assert(accept);
    const int32 previousEvents = recentEvents->CountItems();
    FixtureFolderIdentity accepted(test.acceptance, "destinationNode",
                                   displayedFolder.st_ino, alternateFolder.st_ino);
    window->AddFilter(&accepted);
    assert(accept->Invoke() == B_OK);
    waitFor([&] {
      return accepted.seen && recentEvents->CountItems() > previousEvents &&
             std::string(attention->Text()).find("destination changed") != std::string::npos;
    });
    assert(window->RemoveFilter(&accepted));
    waitFor([&] { return !pane->IsScanning(); });
    assertAbsent();
    fprintf(stderr, "PASS simulated stale identity at request and acceptance: %s\n", test.button);
  }

  send(kMkdir);
  auto *confirm = promptButton("Create folder");
  assert(confirm);
  pane->Navigate(elsewhere.c_str());
  waitFor([&] { return !pane->IsScanning(); });
  assert(elsewhere == pane->Path());
  firstPlace = go->Menu()->FindItem("Original");
  nextPlace = go->Menu()->FindItem("Elsewhere");
  assert(firstPlace && firstPlace->Message()->GetBool("identity probe", false));
  assert(!firstPlace->IsMarked() && nextPlace && nextPlace->IsMarked());
  assert(favorites->CurrentSelection() == 1);
  assert(confirm->Invoke() == B_OK);
  const auto created = sourcePath + "/New folder";
  waitFor([&] { return access(created.c_str(), F_OK) == 0; });
  assert(access((elsewhere + "/New folder").c_str(), F_OK) != 0);
  // Run last: saving and deleting files triggers directory-monitor reloads.
  // Explicit mode only: this interoperability test uses the system clipboard.
  if (argc == 2 && std::string(argv[1]) == "--clipboard") {
    assert(be_clipboard->Lock());
    BMessage savedClipboard(*be_clipboard->Data());
    be_clipboard->Unlock();
    Listi::PutPathsAsText({"first clipboard text"});
    send(kClipboardPaste);
    auto *save = promptButton("Save");
    assert(save);
    // Close the question under the window lock, leaving its reply queued.
    // A second Paste must not swap the first reply's data or reserve a Cut.
    BMessage accept(*save->Message());
    window->FindView("question")->Parent()->MessageReceived(&accept);
    assert(!promptButton("Save"));
    Listi::PutPathsAsText({"second clipboard text"});
    send(kClipboardPaste);
    assert(!promptButton("Save"));
    const auto clipboardFile = std::string(pane->Path()) + "/Clipboard.txt";
    waitFor([&] { return access(clipboardFile.c_str(), F_OK) == 0; });
    std::string contents;
    assert(std::getline(std::ifstream(clipboardFile), contents));
    assert(contents == "first clipboard text");
    assert(unlink(clipboardFile.c_str()) == 0);
    send(kClipboardPaste);
    assert(promptButton("Save"));
    send(kInlineCancel);
    assert(!promptButton("Save"));
    writeArchive();
    const auto archiveRoot = "archive://" + marker + "!/";
    pane->Navigate(archiveRoot.c_str());
    waitFor([&] { return !pane->IsScanning(); });
    Listi::PutFileClipboard({file}, true);
    send(kClipboardPaste);
    assert(!promptButton("Move entries") && !promptButton("Save archive as"));
    waitFor([&] {
      assert(be_clipboard->Lock());
      const bool released = !be_clipboard->Data()->HasString("listi:paste-lease");
      be_clipboard->Unlock();
      return released;
    });
    assert(access(file.c_str(), F_OK) == 0);
    pane->Navigate(elsewhere.c_str());
    waitFor([&] { return !pane->IsScanning(); });
    Listi::PutPathsAsText({"retry"});
    send(kClipboardPaste);
    assert(promptButton("Save"));
    send(kInlineCancel);
    assert(unlink(marker.c_str()) == 0);
    assert(be_clipboard->Lock());
    *be_clipboard->Data() = savedClipboard;
    assert(be_clipboard->Commit(true) == B_OK);
    be_clipboard->Unlock();
    puts("Clipboard: queued confirmation retained original bytes; next paste available");
  }

  // Optional native fixture on a disposable ext4 volume, not a mock.
  if (const char *ext4 = getenv("LISTI_TEST_EXT4_DIR")) {
    std::string fixture = std::string(ext4) + "/Listi-trash-XXXXXX";
    assert(mkdtemp(fixture.data()));
    const auto torrent = fixture + "/test.torrent";
    const auto original = fixture + "/original";
    auto writeTorrent = [&] { assert(std::ofstream(torrent) << "fixture"); };
    writeTorrent();
    Listi::Job job;
    job.action = Listi::Action::Trash;
    job.sources = {torrent};
    const auto direct = Listi::Run(job, {});
    assert(direct.completed == 0 && direct.errors.size() == 1);
    assert(direct.errors.front().find("Haiku has no Trash on this ext4 volume") !=
           std::string::npos);
    assert(access(torrent.c_str(), F_OK) == 0);

    pane->Navigate(fixture.c_str());
    waitFor([&] { return !pane->IsScanning(); });
    auto ask = [&] {
      assert(pane->MatchPattern("*.torrent", true) == 1);
      send(kDelete);
      waitFor([&] { return promptButton("Delete permanently"); });
      const auto *question = dynamic_cast<BTextView *>(window->FindView("question"));
      assert(question && std::string(question->Text()).find("No Trash on ext4 volumes") !=
                         std::string::npos);
      assert(promptButton("Cancel") && !promptButton("Move to Trash"));
    };
    ask();
    send(kInlineCancel);
    assert(!promptButton("Delete permanently"));
    assert(access(torrent.c_str(), F_OK) == 0);

    ask();
    assert(rename(torrent.c_str(), original.c_str()) == 0);
    writeTorrent();
    assert(promptButton("Delete permanently")->Invoke() == B_OK);
    waitFor([&] { return !promptButton("Delete permanently"); });
    // The old inode and the new occupant must both survive this confirmation.
    pane->Reload();
    waitFor([&] { return !pane->IsScanning(); });
    assert(access(torrent.c_str(), F_OK) == 0 && access(original.c_str(), F_OK) == 0);

    ask();
    assert(promptButton("Delete permanently")->Invoke() == B_OK);
    waitFor([&] { return access(torrent.c_str(), F_OK) != 0; });
    assert(access(original.c_str(), F_OK) == 0);
    pane->Navigate(sourcePath.c_str());
    waitFor([&] { return !pane->IsScanning(); });
    assert(unlink(original.c_str()) == 0 && rmdir(fixture.c_str()) == 0);
    puts("ext4 Trash: no silent fallback, Cancel, stale identity and explicit permanent delete OK");
  }

  // Simulate a lost mount with normal directories. Neither a stale pane
  // nor a separate pane may start reading another folder below that mount.
  pane->Navigate(elsewhere.c_str());
  rightPane->Navigate(sourcePath.c_str());
  waitFor([&] { return !pane->IsScanning() && !rightPane->IsScanning(); });
  assert(pane->LocationValid() && rightPane->LocationValid());
  // An ordinary unmount is not an I/O quarantine. Invalidate stale rows
  // immediately, including when no Listi file operation has failed.
  assert(rightPane->MatchPattern("visible.txt", true) == 1);
  assert(rightPane->Selected().size() == 1);
  const auto mountedDevice = rightPane->FolderIdentity().first;
  assert(mountedDevice >= 0);
  BMessage unmounted(B_NODE_MONITOR);
  unmounted.AddInt32("opcode", B_DEVICE_UNMOUNTED);
  unmounted.AddInt32("device", mountedDevice + 1);
  rightPane->MessageReceived(&unmounted);
  assert(sourcePath == rightPane->Path() && rightPane->LocationValid());
  unmounted.ReplaceInt32("device", mountedDevice);
  rightPane->MessageReceived(&unmounted);
  assert(std::string(rightPane->Path()) == "@disks" && rightPane->Selected().empty());
  waitFor([&] { return !rightPane->IsScanning(); });
  rightPane->Navigate(sourcePath.c_str());
  waitFor([&] { return !rightPane->IsScanning(); });
  assert(sourcePath == rightPane->Path() && rightPane->LocationValid());
  puts("Unmount notification invalidates only the affected pane without quarantining a clean mount");

  Listi::InterruptedVolumes().Block(pane->Path());
  BMessage volumeUnavailable(kVolumeUnavailable);
  window->MessageReceived(&volumeUnavailable);
  assert(!pane->LocationValid() && !pane->IsScanning() && pane->Selected().empty());
  waitFor([&] { return !rightPane->IsScanning(); });
  assert(rightPane->LocationValid());
  pane->Reload();
  assert(!pane->IsScanning());
  rightPane->Navigate((elsewhere + "/subfolder").c_str());
  assert(!rightPane->IsScanning() && sourcePath == rightPane->Path());
  pane->Navigate(sourcePath.c_str());
  waitFor([&] { return !pane->IsScanning(); });
  assert(pane->LocationValid() && sourcePath == pane->Path());

  assert(rmdir(created.c_str()) == 0 && rmdir(elsewhere.c_str()) == 0);
  assert(unlink(file.c_str()) == 0 && rmdir(temp) == 0);
  auto *split = dynamic_cast<Listi::WorkspaceSplit *>(left->Parent());
  assert(split);
  CheckWorkspaceSplit(*split, left);
  window->Quit();
  CheckFloatingInspector(app);
  CheckWindowCLIQuit(app);
  puts("Main window: menu shortcuts and workspace routing OK");
}
