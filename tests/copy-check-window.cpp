// SPDX-License-Identifier: MIT
#include "Common.h"
#include "MainWindow.h"
#include "PanelTools.h"
#include "Pane.h"
#include <Application.h>
#include <Button.h>
#include <MenuBar.h>
#include <MenuItem.h>
#include <TextView.h>
#include <StringView.h>
#include <Window.h>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <set>

namespace fs = std::filesystem;
static void Require(bool ok, const char *reason) {
  if (!ok) throw std::runtime_error(reason);
}
template<class F> static void Wait(BWindow *w, const char *reason, F ready) {
  for (int i = 0; i < 500; ++i) {
    w->Lock();
    const bool done = ready();
    w->Unlock();
    if (done) return;
    snooze(20000);
  }
  throw std::runtime_error(reason);
}
static std::string Read(const fs::path &path) {
  std::ifstream in(path);
  return {std::istreambuf_iterator<char>(in), {}};
}
static void Run(BApplication &app) {
  char temp[] = "/tmp/listi-check-copy-XXXXXX";
  Require(mkdtemp(temp), "Cannot create fixture");
  const auto root = fs::canonical(temp), source = root / "source", out = root / "out";
  fs::create_directory(source);
  fs::create_directory(out);
  for (auto name : {"early", "fresh", "late"}) std::ofstream(source / name) << name;
  std::ofstream(out / "early") << "first occupant";

  auto *w = CreateMainWindow(Preferences{}, {}, {}, false, {}, false);
  BMessage layout(kWorkspace);
  layout.AddInt32("workspace", int32(Workspace::tviskipt));
  w->MessageReceived(&layout);
  auto &left = dynamic_cast<Listi::PanelTools *>(w->FindView("first panel tools"))->Files();
  auto &right = dynamic_cast<Listi::PanelTools *>(w->FindView("second panel tools"))->Files();
  auto command = [&](uint32 what) {
    w->MenusBeginning();
    auto *item = dynamic_cast<BMenuBar *>(w->FindView("menu"))->FindItem(what);
    return item && item->IsEnabled() && static_cast<BInvoker *>(item)->Invoke() == B_OK;
  };
  w->Show();
  w->Lock();
  left.Navigate(source.c_str());
  right.Navigate(out.c_str());
  w->Unlock();
  Wait(w, "Files > Check before copying", [&] {
    if (left.IsScanning() || right.IsScanning() || left.Path() != source || right.Path() != out) return false;
    left.FocusList();
    return left.MatchPattern("*", true) == 3 && command(kCheckCopy);
  });
  BWindow *check = nullptr;
  Wait(w, "No check window", [&] {
    for (int i = 0; i < app.CountWindows(); ++i) {
      auto *candidate = app.WindowAt(i);
      if (candidate && std::string(candidate->Title()) == "Check before copying") check = candidate;
    }
    return check != nullptr;
  });
  Wait(check, "Missing preview or wrong existing-name count", [&] {
    auto *summary = dynamic_cast<BTextView *>(check->FindView("copy check summary"));
    auto *scope = dynamic_cast<BTextView *>(check->FindView("copy check scope"));
    auto *toggle = dynamic_cast<BButton *>(check->FindView("copy check toggle"));
    return summary && std::string(summary->Text()) == "3 selected · 1 existing name" && scope &&
        strstr(scope->Text(), "top level only") && toggle && !toggle->IsHidden() &&
        check->FindView("copy check findings")->IsHidden() && toggle->Invoke() == B_OK;
  });
  Wait(check, "Missing path and reason", [&] {
    auto *detail = dynamic_cast<BTextView *>(check->FindView("copy check details"));
    return detail && !detail->IsHidden() && std::string(detail->Text()).find(
        (out / "early").string() + ": destination name already exists.") != std::string::npos;
  });
  Require(Read(out / "early") == "first occupant" && !fs::exists(out / "fresh") &&
          !fs::exists(out / "late"), "Preview changed destination");
  puts("PASS ordinary Files menu: three selected, one existing; detail names it; no files copied");
  check->Lock();
  check->Quit();

  std::ofstream(out / "late") << "late occupant";
  Wait(w, "Files > Copy to other panel", [&] {return left.Selected().size() == 3 && command(kCopy);});
  std::set<int64> answered;
  Wait(w, "Both current conflicts must require normal decisions", [&] {
    auto *skip = dynamic_cast<BButton *>(w->FindView("Skip"));
    if (skip && !skip->IsHidden() && skip->IsEnabled() && skip->Message()) {
      const auto request = skip->Message()->GetInt64("request", -1);
      if (request >= 0 && answered.insert(request).second) Require(skip->Invoke() == B_OK, "Skip failed");
    }
    auto *summary = dynamic_cast<BStringView *>(w->FindView("summary"));
    return summary && strstr(summary->Text(), "1 completed, 2 skipped, 0 errors");
  });
  Require(answered.size() == 2 && Read(out / "early") == "first occupant" &&
          Read(out / "late") == "late occupant" && Read(out / "fresh") == "fresh",
          "Copy replaced an occupant or did not deliver the new file");
  puts("PASS ordinary Copy rechecked both occupied names, preserved their bytes and delivered the free name");
  w->Lock();
  w->Quit();
  fs::remove_all(root);
}
int main() {
  BApplication app("application/x-vnd.Listi-CopyCheckTest");
  try { Run(app); } catch (const std::exception &e) {
    std::cerr << "FAIL " << e.what() << std::endl;
    return 1;
  }
  return 0;
}
