// SPDX-License-Identifier: MIT
#include "Common.h"
#include "ArchiveJobs.h"
#include "VirtualFile.h"
#include "FolderTabs.h"
#include "MainWindow.h"
#include "OperationQueue.h"
#include "UnavailableVolume.h"
#include <sys/stat.h>
#include "StoredFields.h"
#include <atomic>
#include <cstring>
#include "WorkingSets.h"
#include "WindowOverview.h"
#include "PanelTools.h"
#include "ShelfCollections.h"
#include "ShelfCollectionTab.h"
#include <ColumnListView.h>
#include <ColumnTypes.h>
#include "Pane.h"
#include "SavedPlaces.h"
#include "SavedSearches.h"
#include "TerminalPanel.h"
#include <Alert.h>
#include <Application.h>
#include <Button.h>
#include <ListView.h>
#include <MenuBar.h>
#include <NodeMonitor.h>
#include <TextView.h>
#include <Window.h>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
namespace {
std::atomic<const char *> failAppend{nullptr};
std::atomic_int matching{0};
}
extern "C" status_t __real__ZN8BMessage10AddMessageEPKcPKS_(BMessage *, const char *, const BMessage *);
extern "C" status_t __wrap__ZN8BMessage10AddMessageEPKcPKS_(BMessage *self, const char *name, const BMessage *item) {
  const auto *field = failAppend.load();
  if (field && !strcmp(name, field) && ++matching == 2)
    return B_NO_MEMORY;
  return __real__ZN8BMessage10AddMessageEPKcPKS_(self, name, item);
}
using namespace Listi;
namespace fs = std::filesystem;
namespace {
void Check(bool ok, const char *name) {
  std::cout << (ok ? "PASS " : "FAIL ") << name << std::endl;
  if (!ok) std::exit(1);
}
PanelTools &Panel(BWindow &window, int i = 0) {
  return *dynamic_cast<PanelTools *>(window.FindView(i ? "second panel tools" : "first panel tools"));
}
void Command(BWindow &window, uint32 what, int side = 0, int64 tab = -1) {
  BMessage m(what);
  m.AddInt32("pane", side);
  if (tab != -1)
    m.AddInt64("tab", tab);
  window.MessageReceived(&m);
}
void Ready(BWindow &window) {
  window.Unlock();
  const auto until = system_time() + 8000000;
  do {
    snooze(20000);
    window.Lock();
    if (!Panel(window).Files().IsScanning() && !Panel(window, 1).Files().IsScanning())
      return;
    window.Unlock();
  } while (system_time() < until);
  Check(false, "file panes complete navigation in time");
}

template <typename Condition>
void WaitFor(BWindow &window, Condition ready, const char *description) {
  const auto until = system_time() + 8000000;
  while (!ready()) {
    if (system_time() >= until)
      Check(false, description);
    window.Unlock();
    snooze(20000);
    window.Lock();
  }
  Check(true, description);
}

std::string ReadText(const fs::path &path) {
  std::ifstream input(path);
  return {std::istreambuf_iterator<char>(input), {}};
}

bool Enter(TerminalPanel &terminal, const char *command) {
  BMessage text(B_KEY_DOWN), enter(B_KEY_DOWN);
  text.AddString("bytes", command);
  enter.AddString("bytes", "\n");
  return terminal.HandleKey(&text) && terminal.HandleKey(&enter);
}

void CheckWorkingSetRetry(BApplication &app, WorkingWindow &owner, const BMessage &set) {
  BMessage store('wks1'), other;
  other.AddString("name", "Another set");
  auto snapshot = StoredItem(set, "window", 0);
  other.AddMessage("window", &snapshot);
  store.AddMessage("set", &set);
  store.AddMessage("set", &other);
  std::vector<int32> attempted, accepted;
  auto *dialog = CreateWorkingSetDialog(owner, false, [&](BrowserRequest request) {
    const int32 index = request.workingSet->GetInt32("setIndex", -1);
    attempted.push_back(index);
    if (attempted.size() == 2)
      return false;
    accepted.push_back(index);
    return true;
  }, store);
  dialog->Show();
  dialog->Lock();
  auto *list = dynamic_cast<BListView *>(dialog->FindView("working set choices"));
  auto *preview = dynamic_cast<BTextView *>(dialog->FindView("working set preview"));
  auto *button = dynamic_cast<BButton *>(dialog->FindView("working set accept"));
  Check(list && preview && button, "open the working set chooser");
  BMessage submit(*button->Message());
  dialog->MessageReceived(&submit);
  Check(accepted == std::vector<int32>{1} &&
        std::string(button->Label()) == "Open remaining windows" &&
        strstr(preview->Text(), "1 of 3 windows already queued. Remaining: 2."),
        "rejected second request leaves the chooser ready for remaining windows");
  bool acknowledged = false;
  for (int i = 0; i < app.CountWindows(); ++i) {
    auto *alert = dynamic_cast<BAlert *>(app.WindowAt(i));
    if (!alert || !alert->Lock())
      continue;
    if (strstr(alert->TextView()->Text(), "first 1 of 3"))
      acknowledged = alert->ButtonAt(0)->Invoke() == B_OK;
    alert->Unlock();
    if (acknowledged)
      break;
  }
  Check(acknowledged, "partial submission notice states exactly what was queued");
  BMessage selection(*list->SelectionMessage());
  list->Select(1);
  dialog->MessageReceived(&selection);
  Check(std::string(button->Label()) == "Open windows" &&
        strstr(preview->Text(), "Opens 1 new window."),
        "selecting another set does not inherit retry progress");
  list->Select(0);
  dialog->MessageReceived(&selection);
  Check(std::string(button->Label()) == "Open remaining windows", "return to the partial set");
  dialog->MessageReceived(&submit);
  dialog->MessageReceived(&submit); // A second click may already be in the looper queue.
  Check(attempted == std::vector<int32>{1, 2, 2, 3} &&
        accepted == std::vector<int32>{1, 2, 3},
        "retry and a queued double click submit each accepted window exactly once");
  dialog->Unlock();
}

void CheckCopyDestinationTab(BWindow &window, const fs::path &root) {
  auto &panel = Panel(window);
  auto &bar = panel.FolderBar();
  const auto original = bar.Snapshot();
  const auto count = bar.Count();
  const auto path = root / "copy-result";
  fs::create_directory(path);
  struct stat info;
  Check(stat(path.c_str(), &info) == 0, "record copied-to folder identity");
  BMessage destination(kOpenCopyDestination);
  destination.AddString("path", path.c_str());
  destination.AddInt32("device", info.st_dev);
  destination.AddInt64("node", info.st_ino);
  window.MessageReceived(&destination);
  Ready(window);
  Check(bar.Count() == count + 1 && panel.Files().Path() == path.string() &&
        bar.ActiveId() != original.id, "completed destination opens in a new folder tab");
  const auto firstVisit = bar.ActiveId();
  window.MessageReceived(&destination);
  Ready(window);
  Check(bar.Count() == count + 2 && bar.ActiveId() != firstVisit &&
        panel.Files().Path() == path.string(), "an already active destination still opens in a new tab");
  Command(window, kTabClose);
  Ready(window);
  Command(window, kTabClose);
  Ready(window);
  Check(bar.Count() == count && bar.ActiveId() == original.id &&
        bar.Snapshot().state.location == original.state.location, "original tab remains available");

  fs::rename(path, root / "original-result");
  window.MessageReceived(&destination);
  Check(bar.Count() == count, "missing target does not open a tab");
  fs::create_directory(path);
  window.MessageReceived(&destination);
  Check(bar.Count() == count, "same-name replacement does not open a tab");
  fs::remove(path);
  fs::rename(root / "original-result", path);
  InterruptedVolumes().Block(path.string());
  window.MessageReceived(&destination);
  Check(bar.Count() == count && bar.ActiveId() == original.id,
        "an unavailable destination leaves the active tab in place");
}

void CheckCollectionTab(BWindow &window, const fs::path &root) {
  const auto first = root / "shelf-first", second = root / "shelf-second";
  fs::create_directory(first);
  fs::create_directory(second);
  std::ofstream(first / "Note.txt") << "first";
  std::ofstream(second / "Note.txt") << "second";
  Shelf shelf;
  shelf.Add({(second / "Note.txt").string(), (first / "Note.txt").string()});
  const auto store = (root / "test-collections").string();
  ShelfCollections::SaveCurrent(store, "Reverse order", shelf.Snapshot(), nullptr);
  const auto collection = ShelfCollections::Load(store);
  auto &panel = Panel(window);
  const auto folder = panel.Files().CaptureNavigation().location;
  const auto tab = panel.FolderBar().ActiveId();
  Check(panel.OpenCollection(*collection.Find("Reverse order"), store) &&
        panel.Current() == PanelPage::Collection, "open a saved collection beside Files");
  auto *rows = dynamic_cast<BColumnListView *>(panel.Page(panel.Current())->FindView("collection references"));
  WaitFor(window, [&] { return rows && rows->CountRows() == 2; }, "render both references");
  for (int i = 0; i < 2; ++i) {
    auto *row = rows->RowAt(i);
    Check(std::string(static_cast<BStringField *>(row->GetField(0))->String()) == "Note.txt" &&
          std::string(static_cast<BStringField *>(row->GetField(1))->String()) ==
              (i ? first : second).string(),
          "duplicate names retain distinct original folders in saved order");
  }
  rows->AddToSelection(rows->RowAt(0));
  auto *remember = dynamic_cast<BButton *>(panel.Page(panel.Current())->FindView("remember selection"));
  Check(remember && remember->Invoke() == B_OK, "remember the second folder's reference");
  const std::set<std::string> selected{(second / "Note.txt").string()};
  WaitFor(window, [&] { return ShelfCollections::Load(store).Find("Reverse order")->selectedPaths == selected; },
          "write the selected reference to its named collection");
  auto reordered = shelf.Snapshot();
  std::swap(reordered.entries[0], reordered.entries[1]);
  const auto updated = ShelfCollections::SaveCurrent(store, "Reverse order", reordered,
                                                      collection.Find("Reverse order"));
  Check(panel.OpenCollection(*updated.Find("Reverse order"), store), "reopen reordered named collection");
  rows = dynamic_cast<BColumnListView *>(panel.Page(panel.Current())->FindView("collection references"));
  WaitFor(window, [&] { return rows && rows->CountRows() == 2; }, "restore after reordered load");
  Check(rows->CurrentSelection() == rows->RowAt(1) &&
        !rows->CurrentSelection(rows->CurrentSelection()), "restore the verified file, not its former row");
  ApplyCollectionNameRule(*panel.Page(panel.Current()), "nOtE");
  Check(rows->CurrentSelection() && rows->CurrentSelection(rows->CurrentSelection()),
        "literal name rule selects both matching collection references");
  ApplyCollectionNameRule(*panel.Page(panel.Current()), "shelf-first");
  Check(!rows->CurrentSelection() &&
        ShelfCollections::Load(store).Find("Reverse order")->selectedPaths == selected,
        "no basename matches: clear live rows without changing the remembered selection");
  SearchRequest sizeRule;
  sizeRule.expression = "nOtE";
  sizeRule.filters.minimumSize = "7 B";
  sizeRule.filters.maximumSize = "7";
  std::ofstream(first / "Note.txt", std::ios::trunc) << "1234567";
  ApplyCollectionSizeRule(*panel.Page(panel.Current()), sizeRule);
  WaitFor(window, [&] { return rows->CurrentSelection() == rows->RowAt(0) &&
                               !rows->CurrentSelection(rows->CurrentSelection()); },
          "inclusive size bounds use updated bytes on the original reference");
  fs::remove(second / "Note.txt");
  std::ofstream(second / "Note.txt") << "different original";
  Check(panel.OpenCollection(*updated.Find("Reverse order"), store), "reopen with a replacement at the saved path");
  rows = dynamic_cast<BColumnListView *>(panel.Page(panel.Current())->FindView("collection references"));
  WaitFor(window, [&] { return rows && rows->CountRows() == 2; }, "check replaced reference");
  Check(!rows->CurrentSelection(), "replacement at the remembered path is not selected");

  sizeRule.filters.minimumSize = "1";
  sizeRule.filters.maximumSize = "100 B";
  ApplyCollectionSizeRule(*panel.Page(panel.Current()), sizeRule);
  WaitFor(window, [&] { return rows->CurrentSelection() == rows->RowAt(0) &&
                               !rows->CurrentSelection(rows->CurrentSelection()); },
          "matching size on a replacement cannot select the wrong object");

  auto select = [&](PanelPage page) {
    BMessage choice(kPanelPage);
    choice.AddInt32("pane", 0);
    choice.AddInt32("page", int32(page));
    window.MessageReceived(&choice);
    return panel.Current() == page;
  };
  Check(select(PanelPage::Files) && panel.FolderBar().ActiveId() == tab &&
        panel.Files().CaptureNavigation().location == folder && select(PanelPage::Collection),
        "switch back to the same folder tab and return to the same collection");
  Command(window, kClosePanelPage);
  Check(panel.Current() == PanelPage::Files && !panel.Page(PanelPage::Collection) &&
        panel.FolderBar().ActiveId() == tab && shelf.Snapshot().entries.size() == 2,
        "closing the collection tab leaves the ordinary tab and Shelf intact");
}

void CheckManyTabs(BWindow &window, const fs::path &left, const fs::path &right) {
  auto &panel = Panel(window);
  auto &bar = panel.FolderBar();
  auto &files = panel.Files();
  constexpr int count = 128;
  BMessage archive;
  archive.AddInt32("active", 0);
  for (int index = 0; index < count; ++index) {
    BMessage item;
    item.AddString("alias", ("Folder " + std::to_string(index)).c_str());
    item.AddString("location", index % 2 == 0 ? left.c_str() : right.c_str());
    archive.AddMessage("tab", &item);
  }
  bar.RestoreTabs(archive);
  Ready(window);
  const auto first = bar.ActiveId();
  Check(bar.Count() == count && files.Path() == left.string(),
        "restore 128 suspended tabs without opening more windows");
  Command(window, kTabPrevious);
  Ready(window);
  const auto last = bar.ActiveId();
  Check(bar.Index() == count - 1 && last != first && files.Path() == right.string(),
        "switch from the first tab to the end of the overflowing strip");
  for (int index = 0; index < 8; ++index) {
    Command(window, kTabChoose, 0, first);
    Command(window, kTabChoose, 0, last);
  }
  Ready(window);
  files.MatchPattern("two", true);
  Command(window, kTabClose, 0, first);
  Check(bar.Count() == count - 1 && bar.ActiveId() == last &&
        bar.Index() == count - 2 && !files.IsScanning() &&
        files.SelectedPath() == (right/"two").string(),
        "rapid switches and a background close preserve the live tab and selection");
  Command(window, kTabReopen);
  Ready(window);
  Check(bar.Count() == count && bar.ActiveId() == first &&
        bar.Snapshot().alias == "Folder 0" && files.Path() == left.string(),
        "reopen the closed overflow tab by its original identity");
}
}
int main() {
  BApplication app("application/x-vnd.Listi-FolderTabsTest");
  char pattern[] = "/tmp/ListiTabTest-XXXXXX";
  Check(mkdtemp(pattern), "temporary folder created");
  fs::path root = fs::canonical(pattern);
  auto a = root/"alpha", b = root/"beta", c = root/"target";
  fs::create_directories(a); fs::create_directory(b); fs::create_directory(c);
  std::ofstream(a/"one") << "tab payload";
  std::ofstream(b/"two") << "another file";
  const auto folderName = "Blå mappe";
  fs::create_directory(root / folderName);
  std::ofstream(root / folderName / "fixture") << "tab fixture";
  auto job = PrepareArchiveJob(false, {(root / folderName).string()});
  SetArchiveDestination(job, root.string(), "sample.zip");
  Check(Run(job, {}).errors.empty(), "create archive tab fixture");
  const auto zipRoot = OpenArchive((root / "sample.zip").string());
  const auto zipFolder = ChildLocation(zipRoot, folderName);
  Preferences prefs;
  // Closing destination tabs populates this window's Reopen history. Keep
  // the fresh-window visibility checks below independent of that history.
  auto *copyWindow = CreateMainWindow(prefs, {}, {}, false, {}, false);
  copyWindow->Show();
  copyWindow->Lock();
  Panel(*copyWindow).Files().Navigate(a.c_str());
  Ready(*copyWindow);
  CheckCopyDestinationTab(*copyWindow, root);
  copyWindow->Quit();

  std::optional<BrowserRequest> pending;
  bool accepting = false;
  auto open = [&](BrowserRequest request) {
    if (!accepting)
      return false;
    pending = std::move(request);
    return true;
  };
  auto *window = CreateMainWindow(prefs, {}, {}, false, {}, false, {}, open);
  window->Show();
  window->Lock();
  auto &panel = Panel(*window);
  auto &files = panel.Files();
  auto &bar = panel.FolderBar();
  auto &target = Panel(*window, 1).Files();
  const auto fullFrame = window->Frame();
  auto switchTo = [&](Workspace workspace) {
    BMessage m(kWorkspace);
    m.AddInt32("workspace", static_cast<int32>(workspace));
    window->MessageReceived(&m);
  };
  switchTo(Workspace::einn);
  Check(window->Frame().Width() < fullFrame.Width(), "switching to Einn is compact");
  window->ResizeBy(40, 30);
  const auto resized = window->Frame();
  switchTo(Workspace::tviskipt);
  Check(window->Frame() == fullFrame, "leaving Einn restores the previous frame");
  switchTo(Workspace::einn);
  Check(window->Frame() == resized, "returning to Einn remembers a manual resize");
  switchTo(Workspace::tviskipt);
  files.Navigate(a.c_str());
  target.Navigate(c.c_str());
  Ready(*window);
  CheckCollectionTab(*window, root);
  window->Layout(true);
  const float leftWidth = files.Bounds().Width(), rightWidth = target.Bounds().Width();
  auto checkWidths = [&](const char *description) {
    window->Layout(true);
    Check(files.Bounds().Width() == leftWidth && target.Bounds().Width() == rightWidth,
          description);
  };
  Check(bar.Count() == 1 && bar.IsHidden(&bar), "single tab starts hidden");
  Command(*window, kTabAlways);
  Check(!bar.IsHidden(&bar), "always-show makes a single tab visible");
  Command(*window, kTabAlways);
  files.MatchPattern("one", true);
  const auto first = bar.ActiveId();
  Command(*window, kTabDuplicate);
  Ready(*window);
  const auto copy = bar.ActiveId();
  Check(first != copy && bar.Count() == 2 && files.SelectedPath() == (a/"one").string(),
        "duplicate has an independent ID and restores selection");
  checkWidths("opening the tab row preserves both file pane widths");
  Check(bar.Bounds().Width() == leftWidth,
        "the strip fills its pane without centering its content in a narrower view");
  files.Navigate(b.c_str());
  Ready(*window);
  files.MatchPattern("two", true);
  bar.Rename("Work");
  Command(*window, kTabLeft);
  Check(bar.Index() == 0 && bar.ActiveId() == copy && files.SelectedPath() == (b/"two").string(),
        "reorder does not navigate or discard selection");
  Command(*window, kTabNext);
  Ready(*window);
  auto firstState = files.CaptureNavigation();
  Check(bar.ActiveId() == first && firstState.location == a.string() &&
        firstState.history.At(firstState.history.Position()) == a.string() &&
        files.SelectedPath() == (a/"one").string(), "independent history and selection");
  checkWidths("tab navigation preserves the split");
  Command(*window, kCopy);
  Command(*window, kTabPrevious);
  Ready(*window);
  Command(*window, kTabClose);
  Ready(*window);
  Check(bar.Count() == 1 && bar.CanReopen() && bar.ActiveId() == first,
        "closing leaves sibling intact");
  checkWidths("closing a tab preserves the split");
  Command(*window, kTabReopen);
  Ready(*window);
  Check(bar.ActiveId() == copy && bar.Snapshot().alias == "Work" &&
        files.SelectedPath() == (b/"two").string(), "reopening preserves name, ID and selected file");
  const auto savedIndex = bar.Index();
  window->Unlock();
  BMessage capture(kCaptureWorkingWindow), snapshot;
  Check(BMessenger(window).SendMessage(&capture, &snapshot, 1000000, 1000000) == B_OK &&
        snapshot.what == kCaptureWorkingWindow, "capture working set window");
  // Three separate window loopers, each with two tabs in the left pane.
  std::vector<BWindow *> siblings;
  std::vector<BMessenger> selected{BMessenger(window)};
  for (int i = 0; i < 2; ++i) {
    BrowserRequest seed;
    seed.workingSet = snapshot;
    auto *sibling = CreateMainWindow(prefs, {}, {}, false, {}, false, std::move(seed));
    sibling->Show();
    siblings.push_back(sibling);
    selected.emplace_back(sibling);
  }
  for (const char *field : {"window", "tab", "selected"}) {
    matching = 0;
    failAppend = field;
    bool refused = false;
    try { CaptureWorkingSet("Test", selected); }
    catch (const std::runtime_error &) { refused = true; }
    failAppend = nullptr;
    Check(refused && matching == 2, "middle append refuses incomplete working set");
  }
  const auto set = CaptureWorkingSet("Test", selected);
  CheckWorkingSetRetry(app, dynamic_cast<WorkingWindow &>(*window), set);
  int queued = 0;
  QueueWorkingSet(set, [&](BrowserRequest request) {
    const auto panel = StoredItem(*request.workingSet, "panel", 0);
    Check(StoredCount(panel, "tab") == 2, "complete working set preserves both tabs");
    ++queued;
    return true;
  });
  Check(queued == 3, "capture retry queues all three windows");
  bool partialReported = false;
  queued = 0;
  try { QueueWorkingSet(set, [&](BrowserRequest) { return ++queued < 2; }); }
  catch (const std::runtime_error &error) {
    partialReported = std::string(error.what()).find("first 1 of 3") != std::string::npos;
  }
  Check(queued == 2 && partialReported, "queue failure identifies the already submitted window");
  for (auto *sibling : siblings) {
    sibling->Lock();
    sibling->Quit();
  }
  BrowserRequest restore;
  restore.localLayout = true;
  restore.workingSet = snapshot;
  auto *restored = CreateMainWindow(prefs, {}, {}, false, {}, false, std::move(restore));
  restored->Show();
  restored->Lock();
  Ready(*restored);
  auto &restoredTabs = Panel(*restored).FolderBar();
  Check(restoredTabs.Count() == 2 && restoredTabs.Index() == savedIndex &&
        restoredTabs.ActiveId() != copy && restoredTabs.Snapshot().alias == "Work" &&
        restoredTabs.Snapshot().state.location == b.string() &&
        Panel(*restored, 1).Files().CaptureNavigation().location == c.string(),
        "working set restores both panels and active named tab with fresh identity");
  Check(Panel(*restored).Files().SelectedPath() == (b/"two").string(),
        "saved active tab restores its own selection");
  const auto savedAgain = restoredTabs.ArchiveTabs();
  restoredTabs.RestoreTabs(savedAgain);
  Ready(*restored);
  Command(*restored, kTabNext);
  Ready(*restored);
  Check(Panel(*restored).Files().SelectedPath() == (a/"one").string(),
        "suspended tab keeps its own marks when saved again before activation");
  restored->Quit();
  window->Lock();
  std::ofstream(c/"two") << "existing destination";
  // Hold a real file operation at its conflict prompt, not a timing-sensitive
  // large copy. The shell also waits until we send input after detaching.
  Command(*window, kCopy);
  auto *keepBoth = dynamic_cast<BButton *>(window->FindView("Keep both"));
  Check(keepBoth, "original window exposes Keep both on a copy conflict");
  WaitFor(*window, [&] { return !keepBoth->IsHidden(); },
          "copy waits for a conflict decision before detaching");
  Command(*window, Listi::kRightCLI);
  auto *rightCLI = dynamic_cast<TerminalPanel *>(window->FindView(TerminalName(1)));
  Check(rightCLI && rightCLI->Active(), "start independent opposite CLI");
  Command(*window, Listi::kLeftCLI);
  auto *terminal = dynamic_cast<TerminalPanel *>(window->FindView(TerminalName(0)));
  Check(terminal && terminal->Active() && terminal->StartFolder() == b.string(),
        "start docked CLI in the tab to detach");
  const auto session = terminal->SessionId();
  Check(Enter(*terminal, "token=live; printf ready > ../cli-ready; read answer; "
                         "printf '%s:%s' \"$token\" \"$answer\" > ../cli-answer"),
        "send command that waits for input in the original window");
  WaitFor(*window, [&] { return ReadText(root/"cli-ready") == "ready"; },
          "CLI command has started before detaching");
  Command(*window, kTabDetach);
  Check(bar.ActiveId() == copy && terminal->Active() && !pending,
        "a refused window-open request leaves the tab and running shell in place");
  accepting = true;
  Command(*window, kTabDetach);
  Check(pending && pending->cliPlacement == terminal->Placement(),
        "accepted detach captures the CLI placement before releasing the owner");
  window->Unlock();
  auto *opened = CreateMainWindow(prefs, {}, {}, false, {}, false, std::move(*pending));
  opened->Show();
  pending.reset();
  window->Lock();
  Ready(*window);
  Check(bar.Count() == 1 && bar.ActiveId() == first, "detach leaves original tab active");
  BWindow *detached = nullptr;
  for (int i = 0; i < be_app->CountWindows(); ++i) {
    auto *candidate = be_app->WindowAt(i);
    if (candidate != window && candidate && candidate->Lock()) {
      if (candidate->FindView("first panel tools")) { detached = candidate; break; }
      candidate->Unlock();
    }
  }
  Check(detached, "detached native browser opened");
  Check(detached->Bounds().Width() < window->Bounds().Width() &&
        detached->Bounds().Height() < window->Bounds().Height(),
        "detached tab opens a compact Einn window");
  Ready(*detached);
  auto &moved = Panel(*detached);
  auto value = moved.FolderBar().Snapshot();
  Check(value.id == copy && value.alias == "Work" && value.state.location == b.string() &&
        moved.Files().IsEinn() && moved.Files().SelectedPath() == (b/"two").string(),
        "detached Einn retains original tab state");
  auto *status = dynamic_cast<BTextView *>(moved.Files().FindView("status"));
  Check(status && std::string(status->Text()) ==
                      "File operations continue in the original window.",
        "detached window explains where file operations stayed");
  moved.Files().Reload();
  Check(std::string(status->Text()) == "File operations continue in the original window.",
        "the explanation stays while the folder is being read again");
  Ready(*detached);
  Check(std::string(status->Text()) == "File operations continue in the original window." &&
        moved.Files().SelectedPath() == (b/"two").string(),
        "a folder refresh keeps the explanation and selection");
  auto *childCLI = dynamic_cast<TerminalPanel *>(detached->FindView(TerminalName(0)));
  Check(childCLI == terminal && childCLI->Active() && childCLI->SessionId() == session &&
        window->FindView(TerminalName(1)) == rightCLI && rightCLI->Active(),
        "the live terminal follows its lister without moving the opposite terminal");
  for (auto workspace : {Workspace::tviskipt, Workspace::askr, Workspace::smidja,
                         Workspace::einn}) {
    BMessage change(kWorkspace);
    change.AddInt32("workspace", static_cast<int32>(workspace));
    // A folder change can refresh the listing at any time: switch during one.
    moved.Files().Reload();
    detached->MessageReceived(&change);
    Ready(*detached);
    BMessage query(B_GET_PROPERTY), reply;
    query.AddSpecifier("Workspace");
    const BMessenger child(detached);
    detached->Unlock();
    const auto queried = child.SendMessage(&query, &reply, 1000000, 1000000);
    detached->Lock();
    // Another refresh may have started while unlocked; rows and selection are
    // complete only once its scan is done.
    Ready(*detached);
    Check(queried == B_OK && std::string(reply.GetString("result", "")) ==
                                  WorkspaceName(workspace) &&
          moved.FolderBar().ActiveId() == copy &&
          moved.Files().SelectedPath() == (b/"two").string(),
          "detached workspace switch preserves the tab and selection");
  }
  moved.Files().Select(0);
  Check(std::string(status->Text()) != "File operations continue in the original window.",
        "a changed selection replaces the explanation with its summary");
  moved.Files().Select(1);
  Command(*detached, kInlineCancel);
  Check(!keepBoth->IsHidden() && terminal->Active() && terminal->SessionId() == session &&
        ReadText(c/"two") == "existing destination" && !fs::exists(root/"cli-answer"),
        "cancelling in the detached window leaves the original queue and moved CLI waiting");
  Check(Enter(*childCLI, "answer"), "continue the waiting command in the detached lister");
  detached->Unlock();
  Check(keepBoth->Invoke() == B_OK, "continue the file operation in the original window");
  WaitFor(*window, [&] {
    return ReadText(c/"two") == "existing destination" && ReadText(c/"two (2)") == "another file" &&
           ReadText(root/"cli-answer") == "live:answer" && keepBoth->IsHidden();
  }, "copy and transferred CLI complete with the chosen destination and input");
  BMessage closeCLI(Listi::kCloseTerminal);
  detached->Lock();
  closeCLI.AddInt64("terminal placement", childCLI->Placement());
  detached->MessageReceived(&closeCLI);
  detached->Unlock();
  closeCLI.SetInt64("terminal placement", rightCLI->Placement());
  window->MessageReceived(&closeCLI);
  window->Unlock();
  auto until = system_time() + 5000000;
  while (!fs::exists(c/"one") && system_time() < until) snooze(15000);
  std::string bytes;
  std::ifstream(c/"one") >> bytes;
  Check(bytes == "tab" && !fs::exists(b/"one"), "queued copy retained its frozen destination");
  window->Lock();
  auto &rightBar = Panel(*window, 1).FolderBar();
  const auto rightFirst = rightBar.ActiveId();
  Command(*window, kTabDuplicate, 1);
  Ready(*window);
  const auto rightSecond = rightBar.ActiveId();
  target.Navigate(b.c_str());
  Ready(*window);
  target.MatchPattern("two", true);
  Command(*window, kTabClose, 1, rightFirst);
  Check(rightBar.Count() == 1 && rightBar.Index() == 0 &&
        rightBar.ActiveId() == rightSecond && rightBar.CanReopen() &&
        target.SelectedPath() == (b/"two").string() && bar.ActiveId() == first,
        "closing a background tab in the right pane preserves both live tabs and selection");
  Command(*window, kTabClose, 1, rightSecond);
  Check(rightBar.Count() == 1 && rightBar.ActiveId() == rightSecond,
        "the last tab cannot be closed");
  Command(*window, kTabReopen, 1);
  Ready(*window);
  Check(rightBar.Count() == 2 && rightBar.ActiveId() == rightFirst &&
        target.CaptureNavigation().location == c.string(),
        "reopen restores the targeted background tab");
  Command(*window, kTabClose, 1, first);
  Check(rightBar.Count() == 2 && rightBar.ActiveId() == rightFirst,
        "a close target from another pane never falls back to the active tab");
  checkWidths("targeted closes and reopen in the right pane preserve the split");
  Check(rightBar.DescribeTab(rightSecond) == "Tab 1: beta",
        "inactive tab description includes its current index and label");
  Command(*window, kTabOpposite, 1, rightSecond);
  Ready(*window);
  Check(rightBar.ActiveId() == rightFirst && rightBar.Count() == 1 &&
        target.Path() == c.string() && bar.ActiveId() == rightSecond && bar.Count() == 2 &&
        files.SelectedPath() == (b/"two").string(),
        "opposite-side action moves the clicked background tab without replacing either live tab");
  Command(*window, kTabOpposite, 1, rightSecond);
  Check(rightBar.Count() == 1 && bar.Count() == 2,
        "a stale opposite-side target does not move a different tab");
  Command(*window, kLeftCLI);
  auto *movingCLI = dynamic_cast<TerminalPanel *>(window->FindView(TerminalName(0)));
  Check(movingCLI && movingCLI->Active(), "start a CLI for the tab moving between panes");
  const auto movingSession = movingCLI->SessionId();
  Command(*window, kRightCLI);
  Command(*window, kTabOpposite, 0, rightSecond);
  Check(bar.ActiveId() == rightSecond && rightBar.ActiveId() == rightFirst &&
        movingCLI->SessionId() == movingSession && rightCLI->Active(),
        "busy destination leaves both tabs and their CLI sessions intact");
  closeCLI.SetInt64("terminal placement", rightCLI->Placement());
  window->MessageReceived(&closeCLI);
  Command(*window, kTabChoose, 0, first);
  Command(*window, kTabOpposite, 0, rightSecond);
  Ready(*window);
  Check(bar.ActiveId() == first && rightBar.ActiveId() == rightSecond &&
        window->FindView(TerminalName(1)) == movingCLI &&
        movingCLI->Active() && movingCLI->SessionId() == movingSession,
        "moving a background tab carries its live CLI to the opposite pane");
  Command(*window, kTabDetach, 1, rightFirst);
  Check(pending && pending->detached && pending->detached->id == rightFirst &&
        !pending->cliPlacement && rightBar.ActiveId() == rightSecond && movingCLI->Active(),
        "detaching a clicked background tab never takes another tab's CLI");
  pending.reset();
  closeCLI.SetInt64("terminal placement", movingCLI->Placement());
  window->MessageReceived(&closeCLI);
  bar.Rename("");
  files.Navigate(zipRoot.c_str());
  Ready(*window);
  const auto zipTab = bar.ActiveId();
  const auto tabPrefix = "Tab " + std::to_string(bar.Index() + 1) + ": ";
  Check(bar.DescribeTab(zipTab) == tabPrefix + "sample.zip", "archive root tab shows its filename");
  files.Navigate(zipFolder.c_str());
  Ready(*window);
  const auto zipLabel = tabPrefix + folderName;
  Check(bar.DescribeTab(zipTab) == zipLabel, "active tab shows decoded archive folder");
  bar.OpenDirectory(c.c_str());
  Ready(*window);
  Check(bar.DescribeTab(zipTab) == zipLabel, "parked tab shows decoded archive folder");
  Command(*window, kTabChoose, 0, zipTab);
  Ready(*window);
  bar.Rename("My archive");
  Check(bar.DescribeTab(zipTab) == tabPrefix + "My archive", "custom archive tab label wins");
  Check(files.Path() == zipFolder, "display labels do not change archive navigation");
  Check(files.MatchPattern("fixture", true) == 1, "select an archive member");
  auto archiveTabs = bar.ArchiveTabs();
  const auto activeArchive = archiveTabs.GetInt32("active", -1);
  auto savedArchive = StoredItem(archiveTabs, "tab", activeArchive);
  bar.RestoreTabs(archiveTabs);
  Ready(*window);
  Check(files.SelectedPath() == ChildLocation(zipFolder, "fixture"),
        "unchanged archive restores the saved member selection");
  Check(savedArchive.ReplaceString("selectionArchive", "different saved revision") == B_OK &&
        archiveTabs.ReplaceMessage("tab", activeArchive, &savedArchive) == B_OK,
        "model a saved selection from another archive revision");
  bar.RestoreTabs(archiveTabs);
  Ready(*window);
  Check(files.LocationValid() && files.Selected().empty(),
        "another archive revision does not inherit member selection");
  Check(window->QuitRequested(), "original may close independently");
  window->Quit();
  detached->Lock();
  Command(*detached, kTabDuplicate);
  Ready(*detached);
  Check(moved.FolderBar().Count() == 2, "surviving Einn window still accepts tab operations");
  BMessage openSearch(kOpenSearchList);
  SavedSearch search{"Saved search", {b.string(), "two", false}, false};
  search.WriteTo(openSearch);
  moved.Files().MessageReceived(&openSearch);
  Ready(*detached);
  Check(moved.Files().IsSearchList() && moved.Files().MatchPattern("two", true) == 1,
        "working-set fixture selects an existing search hit");
  detached->Unlock();
  BMessage searchSnapshot;
  Check(BMessenger(detached).SendMessage(&capture, &searchSnapshot, 1000000, 1000000) == B_OK,
        "save working set with a search");
  BrowserRequest restoreSearch;
  restoreSearch.localLayout = true;
  restoreSearch.workingSet = searchSnapshot;
  auto *searchWindow = CreateMainWindow(prefs, {}, {}, false, {}, false, std::move(restoreSearch));
  searchWindow->Show();
  searchWindow->Lock();
  Ready(*searchWindow);
  auto &restoredSearch = Panel(*searchWindow).Files();
  auto state = restoredSearch.CaptureNavigation();
  Check(restoredSearch.IsSearchList() && restoredSearch.LocationValid() &&
        state.location.rfind("@set-query:", 0) == 0 && state.history.RecentFolders().empty(),
        "restored working-set search never enters Recent folders");
  Check(restoredSearch.SelectedPath() == (b/"two").string(),
        "restored working-set search marks the same result on its completed snapshot");
  restoredSearch.Navigate(a.c_str());
  Ready(*searchWindow);
  BMessage back(kBack);
  restoredSearch.MessageReceived(&back);
  Ready(*searchWindow);
  Check(restoredSearch.IsSearchList() && restoredSearch.LocationValid() &&
        restoredSearch.CaptureNavigation().history.RecentFolders() == std::vector<std::string>{a.string()},
        "Back reaches restored search while Recent keeps only the visited folder");
  searchWindow->Quit();
  detached->Lock();
  detached->Quit();
  prefs.workspace = Workspace::einn;
  auto *standalone = CreateMainWindow(prefs, {}, {}, false, {}, false, {});
  standalone->Show();
  standalone->Lock();
  Check(standalone->Frame().Width() < fullFrame.Width() && Panel(*standalone).Files().IsEinn(),
        "opening a standalone Einn uses the compact frame");
  Ready(*standalone);
  auto &single = Panel(*standalone);
  const auto singleId = single.FolderBar().ActiveId();
  Command(*standalone, kTabNext);
  Command(*standalone, kTabPrevious);
  Check(single.FolderBar().ActiveId() == singleId && !single.Files().IsScanning(),
        "cycling a single tab does not restart the directory scan");
  single.Files().Navigate(a.c_str());
  Ready(*standalone);
  single.Files().MatchPattern("one", true);
  const auto originalTab = single.FolderBar().ActiveId();
  const int32 device = single.Files().FolderIdentity().first;
  Check(device >= 0, "visited tab records its mounted volume");
  Command(*standalone, kTabDuplicate);
  Ready(*standalone);
  Command(*standalone, kTabClose);
  Ready(*standalone);
  single.FolderBar().OpenDirectory("@disks");
  Panel(*standalone, 1).Files().Navigate("@disks");
  Ready(*standalone);
  BMessage unmount(B_NODE_MONITOR);
  unmount.AddInt32("opcode", B_DEVICE_UNMOUNTED);
  unmount.AddInt32("device", device + 1);
  standalone->MessageReceived(&unmount);
  Check(single.FolderBar().CopyTab(originalTab)->state.location == a.string(),
        "unrelated unmount preserves a suspended tab");
  unmount.ReplaceInt32("device", device);
  standalone->MessageReceived(&unmount);
  Command(*standalone, kTabChoose, 0, originalTab);
  Ready(*standalone);
  Check(std::string(single.Files().Path()) == "@disks" && single.Files().Selected().empty(),
        "suspended tab forgets its detached volume and selection with both panes elsewhere");
  Command(*standalone, kTabReopen);
  Ready(*standalone);
  Check(std::string(single.Files().Path()) == "@disks" && single.Files().Selected().empty(),
        "reopening a closed tab cannot return to a departed mount");
  CheckManyTabs(*standalone, a, b);
  standalone->Quit();
  fs::remove_all(root);
}
