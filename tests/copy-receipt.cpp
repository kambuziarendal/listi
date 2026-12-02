// SPDX-License-Identifier: MIT
#include "ChecksumManifest.h"
#include "CopyReportHistory.h"
#include <TextView.h>
#include "FileRevisionKey.h"
#include "Common.h"
#include "MainWindow.h"
#include "PanelTools.h"
#include "Pane.h"
#include <Application.h>
#include <Button.h>
#include <ColumnListView.h>
#include <MenuBar.h>
#include <MenuField.h>
#include <MenuItem.h>
#include <StringView.h>
#include <TextControl.h>
#include <Window.h>
#include <cassert>
#include <filesystem>
#include <fstream>

namespace fs = std::filesystem;
template<class F> void Wait(BWindow *window, const char *step, F ready) {
  for (int i = 0; i < 750; ++i) {
    assert(window->Lock());
    const bool done = ready();
    window->Unlock();
    if (done) return;
    snooze(20000);
  }
  fprintf(stderr, "Timed out: %s\n", step);
  abort();
}
static std::string Read(const fs::path &path) {
  std::ifstream in(path, std::ios::binary);
  assert(in);
  return {std::istreambuf_iterator<char>(in), {}};
}

int main() {
  setvbuf(stdout, nullptr, _IOLBF, 0);
  BApplication app("application/x-vnd.Listi-copy-receipt-test");
  char scratch[] = "/tmp/listi-receipt-XXXXXX";
  assert(mkdtemp(scratch));
  const auto root = fs::canonical(scratch);
  const auto source = root / "source";
  fs::create_directories(source / "nested");
  std::ofstream(source / "nested" / "binary", std::ios::binary).write("a\0b", 3);
  std::ofstream(source / "change") << "original";
  std::ofstream(source / "collision") << "input";
  auto browser = CreateMainWindow(Preferences{}, {}, {}, false, {}, false);
  BMessage layout(kWorkspace);
  layout.AddInt32("workspace", int32(Workspace::tviskipt));
  browser->MessageReceived(&layout);
  auto pane = [&](const char *name) -> Pane & {
    return dynamic_cast<Listi::PanelTools *>(browser->FindView(name))->Files();
  };
  auto &left = pane("first panel tools"), &right = pane("second panel tools");
  browser->Show();
  auto menu = [&](uint32 what) {
    auto bar = dynamic_cast<BMenuBar *>(browser->FindView("menu"));
    auto action = bar->FindItem(what);
    assert(action && action->IsEnabled());
    return static_cast<BInvoker *>(action)->Invoke() == B_OK;
  };
  auto dialog = [&](const char *title) {
    BWindow *found = nullptr;
    Wait(browser, title, [&] {
      for (int i = 0; i < app.CountWindows(); ++i) {
        auto w = app.WindowAt(i);
        if (w && std::string(w->Title()) == title) found = w;
      }
      return found != nullptr;
    });
    return found;
  };
  for (bool partial : {false, true}) {
    const auto out = root / (partial ? "partial" : "full");
    fs::create_directory(out);
    if (partial) {
      std::ofstream(out / "collision") << "keep";
      std::ofstream(source / "blocked") << "must not replace a directory";
      fs::create_directory(out / "blocked");
    }
    assert(browser->Lock());
    left.Navigate(source.c_str());
    right.Navigate(out.c_str());
    browser->Unlock();
    Wait(browser, "Files > Copy from loaded panels", [&] {
      if (left.IsScanning() || right.IsScanning() || left.Path() != source || right.Path() != out)
        return false;
      assert(left.MatchPattern("*", true) == (partial ? 4 : 3));
      return menu(kCopy);
    });
    if (partial)
      Wait(browser, "Skip occupied target", [&] {
        auto skip = dynamic_cast<BButton *>(browser->FindView("Skip"));
        return skip && !skip->IsHidden() && skip->IsEnabled() && skip->Invoke() == B_OK;
      });
    auto picker = [&] { return dynamic_cast<BMenuField *>(browser->FindView("job-picker")); };
    int64 jobId = 0;
    Wait(browser, "select finished copy in Operations Details", [&] {
      if (picker()->IsHidden()) {
        BMessage show(kShowJobs);
        browser->MessageReceived(&show);
        auto *details = dynamic_cast<BButton *>(browser->FindView("operation details"));
        assert(details && !details->IsHidden() && picker()->IsHidden());
        assert(details->Invoke() == B_OK);
        return false;
      }
      auto item = picker()->Menu()->ItemAt(1);
      if (!item || std::string(item->Label()).find(partial ? "(Review)" : "(Done)") == std::string::npos)
        return false;
      jobId = item->Message()->GetInt64("operation", 0);
      return jobId > 0 && static_cast<BInvoker *>(item)->Invoke() == B_OK;
    });
    const std::string counts = partial ? "3 confirmed copied, 1 skipped, 1 failed, 0 unconfirmed"
                                       : "4 confirmed copied, 0 skipped, 0 failed, 0 unconfirmed";
    Wait(browser, "recorded outcomes in job details", [&] {
      auto history = dynamic_cast<BTextView *>(browser->FindView("history"));
      return history && strstr(history->Text(), counts.c_str());
    });
    const auto saved = Listi::SavedCopyReports();
    assert(!saved.empty());
    std::string savedTitle, savedSummary;
    auto savedReport = Listi::JobReportStore::OpenSnapshot(saved.front(), savedTitle, savedSummary);
    assert(savedReport->CopyOutcomeSummary().find(counts) != std::string::npos);
    const auto page = savedReport->Page(0, 50);
    assert(!page.incomplete && page.outcomes.size() == (partial ? 5 : 4));
    for (const auto &row : page.outcomes) {
      const fs::path file(row.source);
      const auto target = out / fs::relative(file, source);
      assert(row.destination == target.string());
      if (partial && file.filename() == "blocked") {
        assert(row.status == "failed" && !row.detail.empty() && fs::is_empty(target) && fs::is_directory(target));
      } else if (partial && file.filename() == "collision") {
        assert(row.status == "skipped" && Read(target) == "keep");
      } else {
        assert(row.status == "copied");
        if (fs::is_directory(file)) assert(fs::is_directory(target));
        else assert(Read(target) == Read(file));
      }
    }
    printf("PASS reopened copy report vs destination: %s\n", counts.c_str());
    const auto binary = out / "nested" / "binary";
    assert(Read(binary) == std::string("a\0b", 3));
    assert(Read(out / "change") == "original");
    assert(Read(out / "collision") == (partial ? "keep" : "input"));
    if (partial) {
      const auto modified = fs::last_write_time(out / "change");
      std::ofstream(out / "change") << "modified";
      fs::last_write_time(out / "change", modified);
    }
    Wait(browser, "open receipt for selected job", [&] {
      auto save = dynamic_cast<BButton *>(browser->FindView("save-copy-receipt"));
      return save->IsEnabled() && save->Message()->GetInt64("operation", 0) == jobId && save->Invoke() == B_OK;
    });
    auto receipt = dialog("Save copy receipt");
    auto saveAs = [&](const char *leaf, const char *expected) {
      Wait(receipt, "save receipt", [&] {
        auto path = dynamic_cast<BTextControl *>(receipt->FindView("manifest path"));
        path->SetText((out / leaf).c_str());
        return dynamic_cast<BButton *>(receipt->FindView("manifest run"))->Invoke() == B_OK;
      });
      Wait(receipt, expected, [&] {
        return strstr(dynamic_cast<BStringView *>(receipt->FindView("manifest status"))->Text(), expected);
      });
    };
    saveAs("receipt.sha256", partial ? "Saved receipt for 1 files." : "Saved receipt for 3 files.");
    const auto manifest = Read(out / "receipt.sha256");
    assert(manifest.find("  ./nested/binary\n") != std::string::npos && manifest.find(root.string()) == std::string::npos);
    assert((manifest.find("  ./change\n") == std::string::npos) == partial);
    assert((manifest.find("  ./collision\n") == std::string::npos) == partial);
    if (partial) {
      assert(receipt->Lock());
      auto omitted = dynamic_cast<BColumnListView *>(receipt->FindView("manifest rows"));
      assert(omitted->CountRows() >= 2);
      receipt->Unlock();
      fs::rename(binary, root / "saved-binary");
      saveAs("none.sha256", "No verifiable deliveries");
      assert(!fs::exists(out / "none.sha256"));
      fs::rename(root / "saved-binary", binary);
    }
    assert(receipt->Lock());
    receipt->Quit();
    auto moved = root / (partial ? "moved-partial" : "moved-full");
    fs::rename(out, moved);
    assert(browser->Lock());
    left.Navigate(moved.c_str());
    browser->Unlock();
    Wait(browser, "verify moved receipt from Files menu", [&] {
      return !left.IsScanning() && left.Path() == moved && left.MatchPattern("receipt.sha256", true) == 1 &&
             menu(kVerifyChecksumManifest);
    });
    auto verify = dialog("Verify SHA-256 manifest");
    Wait(verify, "verify relative file set", [&] {
      return strstr(dynamic_cast<BStringView *>(verify->FindView("manifest status"))->Text(),
                    partial ? "all 1 entries match" : "all 3 entries match");
    });
    assert(verify->Lock());
    verify->Quit();
    puts(partial ? "PASS partial copy: skipped occupant, same-size edit excluded, zero refused, moved receipt verified."
                 : "PASS full copy: three delivered files including nested binary, moved receipt verified.");
  }
  // Abort a real conflict before commit: neither a skip nor a confirmed failure.
  const auto cancelledOut = root / "cancelled";
  fs::create_directory(cancelledOut);
  std::ofstream(cancelledOut / "collision") << "untouched";
  assert(browser->Lock());
  left.Navigate(source.c_str());
  right.Navigate(cancelledOut.c_str());
  browser->Unlock();
  Wait(browser, "copy one occupied name", [&] {
    if (left.IsScanning() || right.IsScanning() || left.Path() != source || right.Path() != cancelledOut)
      return false;
    left.FocusList();
    return left.MatchPattern("collision", true) == 1 && menu(kCopy);
  });
  Wait(browser, "abort occupied name", [&] {
    auto abortButton = dynamic_cast<BButton *>(browser->FindView("Abort"));
    return abortButton && !abortButton->IsHidden() && abortButton->IsEnabled() && abortButton->Invoke() == B_OK;
  });
  Wait(browser, "cancelled job saved", [&] {
    const auto paths = Listi::SavedCopyReports();
    if (paths.empty()) return false;
    std::string title, summary;
    const auto report = Listi::JobReportStore::OpenSnapshot(paths.front(), title, summary);
    if (report->copyDestination != cancelledOut) return false;
    const auto page = report->Page(0, 50);
    return report->CopyOutcomeSummary().find("0 confirmed copied, 0 skipped, 0 failed, 1 unconfirmed") !=
        std::string::npos && page.outcomes.size() == 1 && page.outcomes.front().source == source / "collision"
        && page.outcomes.front().status == "unprocessed" && !page.outcomes.front().detail.empty();
  });
  assert(Read(cancelledOut / "collision") == "untouched" && Read(source / "collision") == "input");
  puts("PASS ordinary conflict Abort: reopened report records no confirmed delivery; both files unchanged");
  // Matching every reported stat field is not proof of matching delivered bytes.
  const auto current = source / "change";
  struct stat same;
  assert(lstat(current.c_str(), &same) == 0);
  Listi::JobReportStore wrongDigest(source.string());
  wrongDigest.WriteOutcome({current.string(), current.string(), "copied", "", {},
                            std::string(64, '0'), Listi::FileRevisionKey(same)}, true);
  wrongDigest.Seal();
  auto rejected = Listi::SaveCopyReceipt((source / "false.sha256").string(), wrongDigest, {});
  assert(rejected.saved == 0 && rejected.omitted == 1 && !fs::exists(source / "false.sha256"));
  puts("PASS identical observed revision but different delivery digest is not attested.");
  assert(browser->Lock());
  browser->Quit();
  fs::remove_all(root);
}
