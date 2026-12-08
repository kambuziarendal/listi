// SPDX-License-Identifier: MIT
#include "Pane.h"
#include <Application.h>
#include <LayoutBuilder.h>
#include <Window.h>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <sys/stat.h>
#include <unistd.h>

// Observe selection in the same dispatch that completes the requested scan,
// before any later navigation, pulse or watcher message can run.
class ProbeWindow : public BWindow {
public:
  using BWindow::BWindow;
  Pane* observed = nullptr;
  bool captured = false;
  std::vector<std::string> completedSelection;
  void DispatchMessage(BMessage* message, BHandler* handler) override {
    const bool finishing = observed && handler == observed && message->what == kScanDone;
    BWindow::DispatchMessage(message, handler);
    if (finishing && !captured && !observed->IsScanning() && observed->LocationValid()) {
      completedSelection = observed->Selected();
      captured = true;
    }
  }
};

int main() {
  BApplication app("application/x-vnd.Listi-RejectedRevealTest");
  char temp[] = "/tmp/Listi-reveal-XXXXXX", resolved[PATH_MAX];
  if (!mkdtemp(temp) || !realpath(temp, resolved)) return 2;
  std::string root(resolved), a = root + "/A", b = root + "/B";
  if (!(std::ofstream(a) << "A") || !(std::ofstream(b) << "B")) return 2;
  struct stat identity{};
  if (lstat(a.c_str(), &identity)) return 2;
  Preferences prefs;
  auto* pane = new Pane(0, prefs);
  auto* window = new ProbeWindow(BRect(20,20,740,500), "Reveal selection", B_TITLED_WINDOW, 0);
  BLayoutBuilder::Group<>(window, B_VERTICAL).Add(pane);
  window->Show();
  window->Lock();
  auto finish = [&] {
    auto deadline = system_time() + 10000000;
    while (pane->IsScanning() && system_time() < deadline) {
      window->Unlock(); snooze(10000); window->Lock();
    }
    return !pane->IsScanning() && pane->LocationValid() && root == pane->Path();
  };
  bool passed = true;
  auto observe = [&](const char* stage, std::vector<std::string> expected) {
    auto actual = pane->Selected();
    std::cout << stage << ": [";
    for (const auto& path : actual) std::cout << path;
    std::cout << "] " << (actual == expected ? "PASS" : "FAIL") << std::endl;
    passed &= actual == expected;
  };
  pane->Navigate(root.c_str());
  if (!finish() || pane->MatchPattern("A", true) != 1) return 2;
  observe("initial", {a});
  if (pane->MatchPattern("B", true) != 1 || !pane->CanRestorePreviousSelection()) return 2;
  pane->RestorePreviousSelection();
  observe("explicit restore after switching selection", {a});
  pane->Select(0);
  observe("cleared", {});
  pane->RestorePreviousSelection();
  observe("explicit restore after clearing selection", {a});
  pane->Reload();
  if (!pane->IsScanning() || !finish()) return 2;
  observe("ordinary refresh", {a});
  // Keep the looper locked: scan replies cannot dispatch before the refusal.
  pane->Reload();
  if (!pane->IsScanning()) return 2;
  BMessage stale(kRevealSearch);
  stale.AddString("path", b.c_str());
  stale.AddInt64("device", identity.st_dev);
  stale.AddInt64("node", identity.st_ino);
  pane->MessageReceived(&stale);
  observe("after rejected reveal", {});
  window->observed = pane;
  if (!pane->IsScanning() || !finish() || !window->captured) return 2;
  std::cout << "scan completion: ";
  for (const auto& path : window->completedSelection) std::cout << path;
  std::cout << std::endl;
  passed &= window->completedSelection.empty();
  observe("after pending refresh", {});
  passed &= !pane->CanRestorePreviousSelection();
  pane->RestorePreviousSelection();
  observe("rejected reveal discarded selection history", {});

  // Hold the window lock so the displayed row still describes the original B.
  // Renaming keeps its inode alive while a new file takes its old name.
  if (pane->MatchPattern("B", true) != 1 || pane->MatchPattern("A", true) != 1 ||
      rename(b.c_str(), (b + ".original").c_str()) || !(std::ofstream(b) << "new B"))
    return 2;
  pane->RestorePreviousSelection();
  observe("replacement not selected", {a});
  pane->Select(1);
  pane->Select(0);
  pane->RestorePreviousSelection();
  observe("only the surviving original restored", {a});
  pane->Select(0);
  pane->Navigate(root.c_str());
  if (!finish()) return 2;
  passed &= !pane->CanRestorePreviousSelection();
  pane->RestorePreviousSelection();
  observe("new visit did not inherit history", {});
  window->Quit();
  unlink(a.c_str()); unlink(b.c_str()); unlink((b + ".original").c_str()); rmdir(root.c_str());
  return passed ? 0 : 1;
}
