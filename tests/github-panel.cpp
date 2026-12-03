// SPDX-License-Identifier: MIT
// Opt-in network GUI test: supply a public repository, folder, file and an
// independently obtained SHA-256. The destination is always private to this run.
#include "Common.h"
#include "MainWindow.h"
#include "Pane.h"
#include "PanelTools.h"
#include "Sha256.h"
#include <Application.h>
#include <MenuBar.h>
#include <MenuItem.h>
#include <StringView.h>
#include <TextControl.h>
#include <TextView.h>
#include <Window.h>
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>

namespace fs = std::filesystem;

template<class F> void Wait(BWindow *window, const char *step, F ready) {
  for (int i = 0; i < 1500; ++i) {
    assert(window->Lock());
    const bool done = ready();
    window->Unlock();
    if (done) {
      printf("PASS %s\n", step);
      return;
    }
    snooze(20000);
  }
  fprintf(stderr, "Timeout: %s\n", step);
  abort();
}

int main() {
  setvbuf(stdout, nullptr, _IOLBF, 0);
  BApplication app("application/x-vnd.Listi-GitHubPanelTest");
  const char *url = getenv("LISTI_GITHUB_TEST_URL");
  assert(url);
  char path[] = "/tmp/listi-github-XXXXXX";
  assert(mkdtemp(path));
  const auto local = fs::canonical(path);
  Preferences prefs;
  prefs.workspace = Workspace::tviskipt;
  auto window = CreateMainWindow(prefs, {}, {}, false, {}, false);
  auto pane = [&](const char *view) -> Pane & {
    return static_cast<Listi::PanelTools *>(window->FindView(view))->Files();
  };
  auto &source = pane("first panel tools");
  auto &target = pane("second panel tools");
  target.Navigate(local.c_str());
  window->Show();
  Wait(window, "enter repository in panel address", [&] {
    if (source.IsScanning() || target.IsScanning() || local != target.Path()) return false;
    auto field = dynamic_cast<BTextControl *>(source.FindView("path"));
    assert(field);
    field->SetText(url);
    return field->Invoke() == B_OK;
  });
  if (const char *error = getenv("LISTI_GITHUB_TEST_ERROR")) {
    Wait(window, "failed listing shown as an error, not an empty folder", [&] {
      auto status = dynamic_cast<BTextView *>(source.FindView("status"));
      if (source.IsScanning() || source.LocationValid() || !status ||
          std::string(status->Text()).find(error) == std::string::npos) return false;
      printf("Panel: %s\n", status->Text());
      return true;
    });
  } else {
    const char *folder = getenv("LISTI_GITHUB_TEST_FOLDER");
    const char *name = getenv("LISTI_GITHUB_TEST_FILE");
    const char *digest = getenv("LISTI_GITHUB_TEST_SHA256");
    assert(folder && name && digest);
    Wait(window, "open subfolder from repository root", [&] {
      if (source.IsScanning() || !source.LocationValid() ||
          source.MatchPattern(folder, true) != 1) return false;
      BMessage enter(kInvoke);
      source.MessageReceived(&enter);
      return true;
    });
    auto copy = [&] {
      Wait(window, "select regular file and invoke Files / Copy to other panel", [&] {
        if (source.IsScanning() || !source.LocationValid() ||
            source.MatchPattern(name, true) != 1) return false;
        source.FocusList();
        auto item = static_cast<BMenuBar *>(window->FindView("menu"))->FindItem(kCopy);
        return item && item->IsEnabled() && static_cast<BInvoker *>(item)->Invoke() == B_OK;
      });
    };
    copy();
    const fs::path file = local / name;
    Wait(window, "read published file with independently expected SHA-256", [&] {
      std::ifstream input(file, std::ios::binary);
      if (!input) return false;
      const std::string bytes(std::istreambuf_iterator<char>(input), {});
      Listi::Sha256 hash;
      hash.Update(bytes.data(), bytes.size());
      if (hash.Finish() != digest) return false;
      printf("%s: %zu bytes, SHA-256 %s\n", name, bytes.size(), digest);
      return true;
    });
    const std::string occupied = "keep this existing local file";
    std::ofstream(file, std::ios::binary | std::ios::trunc) << occupied;
    copy();
    Wait(window, "second copy refused; occupied file and other names untouched", [&] {
      auto summary = dynamic_cast<BStringView *>(window->FindView("summary"));
      if (!summary || std::string(summary->Text()).find("Copy: 0 completed") != 0) return false;
      std::ifstream input(file, std::ios::binary);
      const std::string bytes(std::istreambuf_iterator<char>(input), {});
      assert(bytes == occupied && std::distance(fs::directory_iterator(local),
                                                fs::directory_iterator{}) == 1);
      puts(summary->Text());
      return true;
    });
  }
  assert(window->Lock());
  window->Quit();
  fs::remove_all(local);
}
